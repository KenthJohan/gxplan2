#include <SDL3/SDL.h>
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "constraints/internal.h"

enum { SIDE      = 64,
	BYTES        = 4 * SIDE * SIDE,
	LEVELS       = 3,
	EFFECT_DRAWS = 48 };
#include "vulkan_images.h"
static test_images_t images;
#include "id_pipeline.h"
#include "temporal_scene.h"

static unsigned                                    declaration_passes;
extern __typeof__(vrx_declare_render_dependencies) __real_vrx_declare_render_dependencies;
bool                                               __wrap_vrx_declare_render_dependencies(vrx_analysis_t *g, vrx_choices_t choices)
{
	declaration_passes++;
	return __real_vrx_declare_render_dependencies(g, choices);
}

static SDL_GPUDevice         *device;
static SDL_GPUTransferBuffer *download;
static SDL_Window            *window;
static SDL_GPUTexture        *target;

static temporal_scene_t setup(bool native, bool audit)
{
	vrx_renderer_t *r;
	if (native) {
		r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.context.target.extent = {SIDE, SIDE}, .debug = audit});
		assert(r);
		test_images_init(&images, *vrx_vulkan_context(r));
	} else {
		assert(SDL_Init(SDL_INIT_VIDEO));
		window = SDL_CreateWindow("VRX temporal", SIDE, SIDE, SDL_WINDOW_HIDDEN);
		device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, audit, "vulkan");
		assert(window && device && SDL_ClaimWindowForGPUDevice(device, window));
		target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = SIDE, .height = SIDE, .layer_count_or_depth = 1, .num_levels = 1});
		download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
		red      = solid(device, (SDL_FColor){1, 0, 0, 1});
		sampler  = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){0});
		assert(target && download && red && sampler);
		r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.device = device, .window = window, .offscreen_target = target});
		assert(r);
	}
	vrx_texture_handle_t colors[] = {vrx_texture_identity(), vrx_texture_identity()};
	return open_views(r, native, material(r, native, false, colors));
}

static void finish(temporal_scene_t *scene)
{
	close_views(scene);
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(scene->renderer));
	if (device) {
		SDL_ReleaseGPUSampler(device, sampler);
		SDL_ReleaseGPUTexture(device, red);
		SDL_ReleaseGPUTexture(device, target);
		SDL_ReleaseGPUTransferBuffer(device, download);
		SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
		SDL_DestroyWindow(window);
		SDL_Quit();
	}
}

static uint64_t ns(clockid_t clock)
{
	struct timespec t;
	assert(!clock_gettime(clock, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static unsigned error_pixels(temporal_scene_t *scene, view_result_t out, selection_t s, unsigned draws)
{
	uint8_t observed[2][BYTES], reference[2][BYTES];
	read_views(device, download, out, observed);
	check_bytes(scene->renderer, device, download, (vrx_buffer_slice_t){out.marker, 0, 24}, out.points);
	unsigned error = 0;
	for (unsigned full = 0; full < 2; full++) {
		if (full) {
			s.source = s.frame;
			s.effect = true;
		}
		view_result_t ref = record_views(scene, s, true, SIDE, draws, EFFECT_DRAWS);
		assert(vrx_renderer_end(scene->renderer));
		read_views(device, download, ref, reference);
		if (!full)
			assert(!memcmp(observed, reference, sizeof observed));
		else
			for (unsigned v = 0; v < 2; v++)
				for (unsigned i = 0; i < BYTES; i += 4)
					error += !!memcmp(observed[v] + i, reference[v] + i, 4);
	}
	return error;
}

int main(int argc, char **argv)
{
	assert(argc == 6);
	bool     native = !strcmp(argv[1], "vulkan"), audit = !strcmp(argv[2], "audit"), train = !strcmp(argv[2], "train");
	unsigned frames = atoi(argv[3]), burst = atoi(argv[4]), policy = atoi(argv[5]);
	budget_t costs[LEVELS][3], limit;
	for (unsigned i = 0; i < LEVELS; i++)
		for (unsigned j = 0; j < 3; j++)
			assert(scanf("%" SCNu64 " %" SCNu64, &costs[i][j].cpu, &costs[i][j].gpu) == 2);
	assert(scanf("%" SCNu64 " %" SCNu64, &limit.cpu, &limit.gpu) == 2);
	temporal_scene_t scene = setup(native, audit);
	timeline_t       t     = {0};
	vrx_renderer_t  *r     = scene.renderer;
	assert(declaration_passes == 2);
	printf("storage=%zu maps=%u markers=%u elements=%zu\n", sizeof t, MAP_VERSIONS * MAP_BYTES, VRX_FRAMES_IN_FLIGHT * 24, vrx_elements_bytes(scene.revision));
	for (unsigned f = 1; f <= frames; f++) {
		unsigned phase = (f - 1) % 16;
		unsigned level = 1;
		if (train)
			level = ((f - 1) / 4) % LEVELS;
		else if (burst)
			level = (phase < 4) + (phase < 10);
		unsigned draws = (unsigned[]){8, 48, 128}[level];
		/* Calibration cycles map, overlay, neither and both. Every
		 * comparison replays the same priority and arrival trace. */
		demand_t d            = {.frame = f, .epoch = 1, .max_age = {4, 2}, .count = 2, .limit = limit, .base = costs[level][0], .extra = {costs[level][1], costs[level][2]}};
		d.requests[f % 2]     = (update_t){MAP_UPDATE, DEFER, f, f + 2, (f % 63 == 0) ? 3 : 1};
		d.requests[1 - f % 2] = (update_t){CONTRIBUTION, SKIP, f, f + 2, 2};
		if (train) {
			d.limit = (budget_t){0, 0};
			if (f % 4 < 2)
				d.requests[f % 2].permission = REQUIRED;
			if (f % 2 == 0)
				d.requests[1 - f % 2].permission = REQUIRED;
		}
		uint64_t cpu = ns(CLOCK_PROCESS_CPUTIME_ID), start = ns(CLOCK_MONOTONIC);
		advance_layers(&scene);
		uint64_t      select    = ns(CLOCK_MONOTONIC);
		selection_t   s         = temporal_select(&t, &d, policy);
		uint64_t      recording = ns(CLOCK_MONOTONIC);
		view_result_t out       = record_views(&scene, s, false, SIDE, draws, EFFECT_DRAWS);
		uint64_t      compiled  = ns(CLOCK_MONOTONIC);
		assert(vrx_renderer_end(r));
		uint64_t issued = ns(CLOCK_MONOTONIC);
		temporal_issue(&t, s);
		uint64_t wait = ns(CLOCK_MONOTONIC);
		if (device)
			assert(SDL_WaitForGPUIdle(device));
		else
			assert(vkDeviceWaitIdle(images.context.gpu.device) == VK_SUCCESS);
		uint64_t retire = ns(CLOCK_MONOTONIC);
		assert(temporal_complete(&t, f, true));
		uint64_t end                    = ns(CLOCK_MONOTONIC);
		cpu                             = ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
		uint64_t             scheduling = recording - select + wait - issued + end - retire;
		vrx_renderer_stats_t stats      = vrx_renderer_stats(r);
		vrx_compile_stats_t  a          = stats.compile;
		assert(stats.outcome == VRX_FRAME_SUBMITTED && a.emitted_draws == 2 * (draws + 1) + s.effect * EFFECT_DRAWS);
		assert(a.live_groups == 3u + s.refresh + s.effect && declaration_passes == 2);
		unsigned error = audit ? error_pixels(&scene, out, s, draws) : 0;
		printf("frame=%u level=%u source=%" PRIu64 " refresh=%u effect=%u forced=%u superseded=%u pending=%u deadline=%" PRIu64 " over=%u predicted_cpu=%" PRIu64 " predicted_gpu=%" PRIu64
		       " wall=%" PRIu64 " cpu=%" PRIu64 " scheduler=%" PRIu64 " record=%" PRIu64 " compile=%" PRIu64 " wait=%" PRIu64 " error=%u"
		       " draws=%u passes=%u copies=%u requested=%u useful=%" PRIu64 " transferred=%" PRIu64 " t1=%" PRIu64 " t2=%zu peak=%" PRIu64 " transient=%" PRIu64 "\n",
		f, level, s.source, s.refresh, s.effect, s.forced, s.superseded, !!t.pending.source, s.update.deadline, s.over, s.cost.cpu, s.cost.gpu,
		end - start, cpu, scheduling, compiled - recording, a.compile_ns, retire - wait, error, a.emitted_draws, a.render_passes, a.emitted_copies, a.requested_copies, a.useful_bytes, a.transferred_bytes, a.t1_bytes, stats.command_bytes, a.peak_bytes, a.transient.retained);
	}
	finish(&scene);
}
