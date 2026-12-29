/* One process per strategy. Only the audit reads back images and buffers. */
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include <time.h>

enum { SIDE = 256,
	N       = 10000,
	CAP     = 8192,
	SAMPLES = 101,
	WARM    = 6,
	BYTES   = N * 64,
	IMAGE   = SIDE * SIDE * 4 };
#include "vulkan_images.h"
static test_images_t images;
#include "id_pipeline.h"
#include "readback.h"
#include "visibility.h"
#include "../../src/backend/sdlgpu/internal.h"
#include <sys/resource.h>

static SDL_GPUDevice         *device;
static SDL_GPUTexture        *target;
static SDL_GPUTransferBuffer *download;
static SDL_Window            *window;
static vrx_renderer_t        *r;
static vrx_render_draw_t      draw;
static vrx_texture_view_t     color, sample;
static vrx_buffer_handle_t    vertices, indices;
static bool                   audit;
static unsigned               strategy, scene;
static Candidate              objects[N];
static uint32_t               ids[2][N];
static Visibility             visibility;
static uint64_t               validation, replay;
extern uint64_t               peak_device_bytes(void);

extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
extern __typeof__(vkx_replay)            __real_vkx_replay;
extern __typeof__(vrx_t2_sdlgpu_replay)  __real_vrx_t2_sdlgpu_replay;

const char *__wrap_vrx_validate_commands(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, vrx_validated_frame_t *frame)
{
	uint64_t    start = SDL_GetTicksNS();
	const char *error = __real_vrx_validate_commands(b, list, frame);
	validation        = SDL_GetTicksNS() - start;
	return error;
}

bool __wrap_vkx_replay(const vrx_backend_t *b, const vrx_validated_frame_t *frame, const vkx_image_t *images_out)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vkx_replay(b, frame, images_out);
	replay         = SDL_GetTicksNS() - start;
	return ok;
}

bool __wrap_vrx_t2_sdlgpu_replay(const vrx_backend_t *b, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *const *targets, const vrx_validated_frame_t *frame)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_t2_sdlgpu_replay(b, cmd, targets, frame);
	replay         = SDL_GetTicksNS() - start;
	return ok;
}

static uint64_t cpu(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void drain(void)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkQueueWaitIdle(images.queue) == VK_SUCCESS);
}

static void open_scene(bool native)
{
	vrx_renderer_desc_t config = {.limits = {2 * 1024 * 1024 + 512, 256, 256, 2 * 1024 * 1024, 2 * N + 8}, .encoders = {1, 2 * N, 8 * 1024 * 1024}};
	if (native) {
		r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.renderer = config, .context.target.extent = {SIDE, SIDE}, .debug = audit});
		assert(r);
		test_images_init(&images, *vrx_vulkan_context(r));
	} else {
		assert(SDL_Init(SDL_INIT_VIDEO));
		window = SDL_CreateWindow("VRX tables", SIDE, SIDE, SDL_WINDOW_HIDDEN);
		device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, audit, "vulkan");
		assert(window && device && SDL_ClaimWindowForGPUDevice(device, window));
		target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = SIDE, .height = SIDE, .layer_count_or_depth = 1, .num_levels = 1});
		download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
		red      = solid(device, (SDL_FColor){1, 0, 0, 1});
		blue     = solid(device, (SDL_FColor){0, 0, 1, 1});
		sampler  = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){0});
		assert(target && download && sampler);
		r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.renderer = config, .device = device, .window = window, .offscreen_target = target});
		assert(r);
	}

	draw.pipeline = make_pipeline(r, native, visibility_vertex, sizeof visibility_vertex, (vrx_layout_t){1, 64, 64});
	draw.material = material(r, native, false, (vrx_texture_handle_t[]){vrx_texture_identity(), vrx_texture_identity()});
	vrx_material_views_t views;
	assert(vrx_renderer_material_views(r, draw.material, &views));
	sample = views.views[0];
	color  = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, (float[]){-1, -1, 2, -1, -1, 2}, &vertices));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){6, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, (uint16_t[]){0, 1, 2}, &indices));

	candidates(objects, N, SIDE);
	if (scene == 2)
		for (unsigned i = 0; i < N; i++)
			objects[i].m[8] = i;
}

static void close_scene(void)
{
	drain();
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(r));
	if (device) {
		SDL_ReleaseGPUSampler(device, sampler);
		SDL_ReleaseGPUTexture(device, red);
		SDL_ReleaseGPUTexture(device, blue);
		SDL_ReleaseGPUTransferBuffer(device, download);
		SDL_ReleaseGPUTexture(device, target);
		SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
		SDL_DestroyWindow(window);
		SDL_Quit();
	}
}

typedef struct {
	uint64_t            wall, prepare, pack, record, submit, validate, replay, t2;
	unsigned            step, requested[2];
	vrx_compile_stats_t stats;
} Frame;

static void inspect(FILE *file, unsigned slot, const Frame *sample_frame, const Frustum views[2], const vrx_version_t *uploads)
{
	static uint8_t   pixels[IMAGE];
	static Candidate expected[N];
	static bool      selected[N];
	unsigned         argument = 4;
	drain();
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download_bytes(&images, pixels, IMAGE);
	for (unsigned i = 0; i < 2; i++) {
		unsigned n = visible_ids(objects, N, views + i, ids[i]);
		assert(n == sample_frame->requested[i]);
		unsigned kept = n > CAP ? CAP : n;
		unsigned lit  = 0;
		for (unsigned j = 0; j < SIDE * SIDE / 2; j++)
			lit += pixels[4 * (j + (1 - i) * SIDE * SIDE / 2)] != 0;
		assert(lit == kept);
		vrx_buffer_slice_t payload = uploads[2 * i].extent.buffer;
		check_bytes(r, device, download, uploads[2 * i + 1].extent.buffer, views + i);
		if (strategy == GPU_INDIRECT) {
			check_bytes(r, device, download, payload, objects);
			audit_visibility(&visibility, r, device, download, slot, i, payload, ids[i], n);
		} else {
			memset(selected, 0, sizeof selected);
			for (unsigned j = 0; j < kept; j++) {
				expected[j]         = objects[ids[i][j]];
				selected[ids[i][j]] = true;
			}
			unsigned tail = kept;
			for (unsigned j = 0; j < N; j++)
				if (!selected[j])
					expected[tail++] = objects[j];
			assert(tail == N);
			check_bytes(r, device, download, payload, expected);
			if (strategy == CPU_INDIRECT && kept)
				check_bytes(r, device, download, uploads[argument++].extent.buffer, &(vrx_indexed_arguments_t){3, kept, 0, 0, 0});
		}
	}
	assert(fwrite(pixels, 1, IMAGE, file) == IMAGE);
}

static Frame frame(unsigned step, FILE *file, bool drained)
{
	static const unsigned populations[][2] = {{CAP, 6000}, {1537, 9900}, {6000, 6000}, {N, 512}, {0, 0}, {512, 0}, {0, 6000}, {0, 0}};
	bool                  gpu              = strategy == GPU_INDIRECT;
	Frame                 f                = {.step = step};
	Frustum               views[2];
	unsigned              kept[2];
	uint64_t              start = SDL_GetTicksNS();
	for (unsigned i = 0; i < 2; i++) {
		unsigned n = populations[step % 4 + (scene == 1 ? 4 : 0)][i];
		views[i]   = camera(i, i && scene != 2 ? N - n : 0, n);
		/* Sorted columns have a known contiguous range. GPU runs
		 * receive only the frustum. Never build a host list for them. */
		f.requested[i] = gpu || scene == 2 ? n : visible_ids(objects, N, views + i, ids[i]);
		kept[i]        = f.requested[i] > CAP ? CAP : f.requested[i];
	}
	uint64_t      prepared = SDL_GetTicksNS();
	vrx_encoder_t e        = gpu ? vrx_plan_begin(r, visibility.plan, 0, color) : vrx_graph_begin(r, color);
	assert(e.worker);
	unsigned slot = r->backend.ring.frame_index;
	assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = vertices, .count = 3, .stride = 8, .origin = VRX_IMPORTED_INITIALIZED}));
	assert(vrx_graph_indices(e, 2, (vrx_buffer_slice_t){indices, 0, 6}, VRX_INDEX_U16, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_texture(e, 3, sample));
	if (!gpu)
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, VIEW_B + TARGET));
	uint64_t bound = SDL_GetTicksNS();
	for (unsigned i = 0; i < 2; i++)
		upload_candidates(e, i, objects, N, views + i, ids[i], gpu || scene == 2 ? 0 : kept[i]);
	uint64_t packed = SDL_GetTicksNS();
	for (unsigned i = 0; i < 2; i++) {
		visibility_draw(e, draw, i, strategy, gpu ? 0 : kept[i]);
		if (gpu)
			visibility_dispatch(&visibility, e, slot, i, false);
	}
	uint64_t recorded = SDL_GetTicksNS();
	if (!vrx_renderer_compile(r)) {
		fprintf(stderr, "%s %s\n", SDL_GetError(), vrx_logical_error());
		abort();
	}
	vrx_version_t uploads[6];
	if (audit) {
		unsigned requests = r->commands.stats.uploads.reservations;
		assert(requests >= 4 && requests <= 6);
		for (unsigned j = 0; j < requests; j++)
			assert(vrx_renderer_upload_version(r, j, j + 1, uploads + j));
	}
	uint64_t compiled = SDL_GetTicksNS();
	validation = replay = 0;
	assert(vrx_renderer_submit(r));
	uint64_t end = SDL_GetTicksNS();
	if (drained)
		drain();
	f.wall     = SDL_GetTicksNS() - start;
	f.prepare  = prepared - start;
	f.pack     = packed - bound;
	f.record   = recorded - prepared - f.pack;
	f.submit   = end - compiled;
	f.validate = validation;
	f.replay   = replay;
	f.t2       = r->commands.head;
	f.stats    = vrx_renderer_stats(r).compile;
	if (audit)
		inspect(file, slot, &f, views, uploads);
	return f;
}

static void report(Frame f)
{
	vrx_compile_stats_t c = f.stats;
	printf("step=%u a=%u b=%u wall=%" PRIu64 " prepare=%" PRIu64 " pack=%" PRIu64 " record=%" PRIu64 " compile=%" PRIu64 " resolve=%" PRIu64 " emit=%" PRIu64 " instance=%" PRIu64 " submit=%" PRIu64 " validate=%" PRIu64 " replay=%" PRIu64 " peak=%" PRIu64 " t1=%" PRIu64 " t2=%" PRIu64 " draws=%u dispatch=%u bytes=%" PRIu64 " copies=%u tables=%u\n",
	f.step, f.requested[0], f.requested[1], f.wall, f.prepare, f.pack, f.record, c.compile_ns, c.resolve_ns, c.emit_ns, c.instance_ns, f.submit, f.validate, f.replay, c.peak_bytes, c.t1_bytes, f.t2, c.emitted_draws, c.dispatches, c.transferred_bytes, c.emitted_copies, c.uploads.table_bytes);
}

int main(int argc, char **argv)
{
	assert(argc == 4 || argc == 5);
	strategy   = atoi(argv[2]);
	scene      = atoi(argv[3]);
	audit      = argc == 5;
	FILE *file = audit ? fopen(argv[4], "wb") : NULL;
	assert(!audit || file);
	uint64_t start = SDL_GetTicksNS();
	open_scene(atoi(argv[1]));
	uint64_t opened  = SDL_GetTicksNS();
	unsigned scratch = 0;
	if (strategy == GPU_INDIRECT) {
		visibility_setup(&visibility, r, N, CAP, false);
		for (unsigned j = MASK; j <= RECORDS; j++)
			scratch += output_offset(&visibility, 1, j) + visibility.sizes[j - MASK];
	}
	printf("base=%" PRIu64 " setup=%" PRIu64 " scratch=%u\n", opened - start, SDL_GetTicksNS() - opened, scratch);
	for (unsigned i = 0; i < (audit ? 12 : WARM); i++)
		report(frame(i, file, false));
	if (audit)
		assert(!fclose(file));
	else {
		for (unsigned pass = 0; pass < 2; pass++) {
			Frame samples[SAMPLES];
			drain();
			uint64_t begin = SDL_GetTicksNS(), process = cpu();
			for (unsigned i = 0; i < SAMPLES; i++)
				samples[i] = frame(i, NULL, pass);
			drain();
			uint64_t elapsed = SDL_GetTicksNS() - begin;
			process          = cpu() - process;
			printf("drained=%u elapsed=%" PRIu64 " cpu=%" PRIu64 "\n", pass, elapsed, process);
			for (unsigned i = 0; i < SAMPLES; i++)
				report(samples[i]);
		}
		struct rusage usage;
		assert(!getrusage(RUSAGE_SELF, &usage));
		printf("rss=%ld peak_vk=%" PRIu64 "\n", usage.ru_maxrss * 1024, peak_device_bytes());
	}
	if (strategy == GPU_INDIRECT)
		visibility_release(&visibility, r);
	close_scene();
}
