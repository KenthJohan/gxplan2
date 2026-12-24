/* Exercise the actual paused example. Replace the presentation target and
 * user input only. Read the last image after the continuous window drains. */
#include "graph.h"
#include <SDL3/SDL.h>
#include <vrx/vrx_sdlgpu.h>
#include "backend/internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum { WIDTH   = 1120,
	HEIGHT     = 700,
	BYTES      = WIDTH * HEIGHT * 4,
	WARM       = 32,
	MAX_FRAMES = 3001 };
#include "vulkan_images.h"

static SDL_GPUDevice  *device;
static SDL_GPUTexture *target;
static SDL_Window     *window;
static uint64_t        extract_ns;
#ifdef VRX_PAIRED
#include "../graph/intervals.h"
#else
static uint64_t validation_ns;
#endif

extern __typeof__(vrx_sdlgpu_create)     __real_vrx_sdlgpu_create;
extern __typeof__(vrx_vulkan_create)     __real_vrx_vulkan_create;
extern __typeof__(vrx_renderer_destroy)  __real_vrx_renderer_destroy;
extern __typeof__(field_extract)         __real_field_extract;
extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
extern __typeof__(render_frame)          __real_render_frame;

vrx_renderer_t *__wrap_vrx_sdlgpu_create(const vrx_sdlgpu_desc_t *d)
{
	window = d->window;
	assert(SDL_HideWindow(window));
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	assert(device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
	assert(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM);
	target = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
	                                      .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1});
	assert(target);
	return __real_vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .device = device, .offscreen_target = target});
}

vrx_renderer_t *__wrap_vrx_vulkan_create(const vrx_vulkan_desc_t *d)
{
	assert(SDL_HideWindow(d->window));
	return __real_vrx_vulkan_create(&(vrx_vulkan_desc_t){.context.target.extent = {WIDTH, HEIGHT}});
}

bool __wrap_vrx_renderer_destroy(vrx_renderer_t *r)
{
	assert(__real_vrx_renderer_destroy(r));
	if (device) {
		SDL_ReleaseGPUTexture(device, target);
		SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
	}
	return true;
}

bool __wrap_SDL_PollEvent(SDL_Event *event)
{
	static unsigned cursor;
	const char     *keys = getenv("KEYS");
	if (!keys[cursor])
		return false;
	*event = (SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = (SDL_Keycode)keys[cursor++]}};
	return true;
}

void __wrap_field_extract(const Field *field, Asteroid *bodies, Vec2 *velocities)
{
	uint64_t start = SDL_GetTicksNS();
	__real_field_extract(field, bodies, velocities);
	extract_ns = SDL_GetTicksNS() - start;
}

#ifndef VRX_PAIRED
const char *__wrap_vrx_validate_commands(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, vrx_validated_frame_t *frame)
{
	uint64_t    start = SDL_GetTicksNS();
	const char *error = __real_vrx_validate_commands(b, list, frame);
	validation_ns     = SDL_GetTicksNS() - start;
	return error;
}

#endif
static void drain(vrx_renderer_t *r)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(vrx_vulkan_context(r)->gpu.device) == VK_SUCCESS);
}

static void capture(vrx_renderer_t *r)
{
	static uint8_t bgra[BYTES];
	if (device) {
		SDL_GPUTransferBuffer *download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
		SDL_GPUCommandBuffer  *cmd      = SDL_AcquireGPUCommandBuffer(device);
		assert(cmd && download);
		SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
		assert(pass);
		SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = target, .w = WIDTH, .h = HEIGHT, .d = 1},
		&(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
		SDL_EndGPUCopyPass(pass);
		assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
		const void *data = SDL_MapGPUTransferBuffer(device, download, false);
		assert(data);
		memcpy(bgra, data, BYTES);
		SDL_UnmapGPUTransferBuffer(device, download);
		SDL_ReleaseGPUTransferBuffer(device, download);
	} else {
		test_images_t images;
		test_images_init(&images, *vrx_vulkan_context(r));
		test_download(&images, bgra);
		test_images_fini(&images);
		for (size_t i = 0; i < BYTES; i += 4) {
			uint8_t red = bgra[i];
			bgra[i]     = bgra[i + 2];
			bgra[i + 2] = red;
		}
	}
	FILE *file = fopen(getenv("CAPTURE"), "wb");
	assert(file && fwrite(bgra, BYTES, 1, file) == 1 && !fclose(file));
}

static uint64_t process_ns(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return UINT64_C(1000000000) * t.tv_sec + t.tv_nsec;
}

#ifndef VRX_PAIRED
typedef struct {
	vrx_renderer_stats_t stats;
	uint64_t             extract, validation;
} timed_frame_t;
#endif

#ifdef VRX_CONTROL
bool __wrap_render_frame(const Scene *scene, const Field *field, bool arrows, FrameStats *inspect)
#else
vrx_frame_outcome_t __wrap_render_frame(const Scene *scene, const Field *field, bool arrows)
#endif
{
#ifdef VRX_CONTROL
	assert(!inspect);
#endif
	static timed_frame_t samples[WARM + MAX_FRAMES];
	unsigned             frames = atoi(getenv("FRAMES"));
	assert(frames && frames <= MAX_FRAMES);
	uint64_t start = 0, cpu = 0;
	for (unsigned i = 0; i < WARM + frames; ++i) {
		if (i == WARM) {
			drain(scene->renderer);
			cpu   = process_ns();
			start = SDL_GetTicksNS();
		}
		extract_ns = 0;
#ifdef VRX_CONTROL
		assert(__real_render_frame(scene, field, arrows, NULL));
#else
		assert(__real_render_frame(scene, field, arrows) == VRX_FRAME_SUBMITTED);
#endif
#ifdef VRX_PAIRED
		samples[i] = (timed_frame_t){vrx_renderer_stats(scene->renderer), intervals, extract_ns};
#else
		samples[i] = (timed_frame_t){vrx_renderer_stats(scene->renderer), extract_ns, validation_ns};
#endif
	}
	drain(scene->renderer);
	uint64_t elapsed = SDL_GetTicksNS() - start;
	cpu              = process_ns() - cpu;
	capture(scene->renderer);
#ifdef VRX_PAIRED
	printf("elapsed_ns=%" PRIu64 " process_ns=%" PRIu64 " retained_B=%zu\n", elapsed, cpu, retained(scene->renderer));
	for (unsigned i = 0; i < WARM + frames; i++)
		report(samples + i, i);
#else
	printf("count=%u overlay=%u stride=%u warm=%u frames=%u elapsed_ns=%" PRIu64 " process_ns=%" PRIu64 "\n",
	field->count, arrows, STRIDE, WARM, frames, elapsed, cpu);
	for (unsigned i = 0; i < WARM + frames; ++i) {
		timed_frame_t       s = samples[i];
		vrx_compile_stats_t a = s.stats.compile;
		assert(s.stats.outcome == VRX_FRAME_SUBMITTED && a.input_draws == 2 && a.requested_copies == 3 && a.useful_bytes == a.transferred_bytes);
		printf("frame=%u extract_ns=%" PRIu64 " compile_ns=%" PRIu64 " validation_ns=%" PRIu64 " frame_ns=%" PRIu64
		       " draws=%u dispatches=%u instances=%" PRIu64 " copies=%u transfer_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu peak_B=%" PRIu64 "\n",
		i + 1, s.extract, a.compile_ns, s.validation, s.stats.cpu_frame_ns, a.emitted_draws, a.dispatches, a.instances,
		a.emitted_copies, a.transferred_bytes, a.t1_bytes, s.stats.command_bytes, a.peak_bytes);
	}
#endif
#ifdef VRX_CONTROL
	return true;
#else
	return VRX_FRAME_SUBMITTED;
#endif
}
