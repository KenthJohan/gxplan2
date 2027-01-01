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

enum { SIDE = 512,
	N       = 100000,
	BYTES   = N * 64,
	IMAGE   = SIDE * SIDE * 4 };
#include "vulkan_images.h"
static test_images_t images;
#include "id_pipeline.h"
#include "readback.h"
#include "measure.h"
static const uint32_t shader[] =
#include "scene.h"
;
static const vrx_layout_t layout = {1, 64, 64};
typedef struct {
	float m[16];
} Transform;
static Transform              scene[N];
static uint32_t               generations[N];
static SDL_GPUDevice         *device;
static SDL_GPUTexture        *target;
static SDL_GPUTransferBuffer *download;
static SDL_Window            *window;
static vrx_renderer_t        *r;
static vrx_pipeline_handle_t  pipeline;
static vrx_material_handle_t  paint;
static vrx_texture_view_t     color, sample;
static vrx_buffer_handle_t    tables[3], vertices, indices;
static bool                   audit, updates;
static unsigned               strategy, span;
static vrx_compute_handle_t   scatter;
static uint64_t               edited[N];
static unsigned               rate, pattern, step, useful;
uint64_t                      vrx_graph_ns[3];

static void advance(void)
{
	++step;
	useful = 0;
	for (unsigned i = 0; i < N; ++i) {
		if ((i * (pattern ? 7919 : 1) + step * 137) % N < rate * 1000) {
			edited[i]      = step;
			scene[i].m[4]  = (1 + (step % 127)) / 128.f;
			scene[i].m[12] = (((i % 400) * 2 + 1.f + (step % 2) * .125f) / SIDE - 1);
		}
		useful += edited[i] > (step > 3 ? step - 3 : 0);
	}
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
	vrx_renderer_desc_t config = {.limits = {10 * 1024 * 1024 + 512, 256, 256, 10 * 1024 * 1024, 100004}, .encoders = {1, N, 32 * 1024 * 1024}};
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
	if (strategy == 6) {
		static const uint32_t shader_code[] =
#include "scatter.h"
		;
		assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){shader_code, sizeof shader_code, 1, 1}, &scatter));
	}
	pipeline = make_pipeline(r, native, shader, sizeof shader, layout);
	paint    = material(r, native, false, (vrx_texture_handle_t[]){vrx_texture_identity(), vrx_texture_identity()});
	vrx_material_views_t views;
	assert(vrx_renderer_material_views(r, paint, &views));
	sample = views.views[0];
	color  = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, (float[]){-1, -1, 2, -1, -1, 2}, &vertices));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){6, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, (uint16_t[]){0, 1, 2}, &indices));
	for (unsigned i = 0; i < N; i++) {
		generations[i] = 1;
		scene[i]       = (Transform){{[0] = 1.f / SIDE, [1] = 1.f / SIDE, [4] = 1.f, [8] = i, [12] = ((i % 400) * 2 + 1.f) / SIDE - 1, [13] = ((i / 400) * 2 + 1.f) / SIDE - 1}};
	}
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
	uint64_t             record, submit, wall;
	uint64_t             index, coverage, overlap;
	unsigned             useful;
	vrx_renderer_stats_t stats;
	uint64_t             prepare, wait;
	unsigned             slot;
} Frame;

static void inspect(FILE *file, vrx_buffer_slice_t payload, vrx_buffer_slice_t records)
{
	static uint8_t pixels[IMAGE];
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download_bytes(&images, pixels, IMAGE);
	check_bytes(r, device, download, payload, scene);
	static vrx_instance_record_t expected[N];
	for (unsigned i = 0; i < N; i++)
		expected[i] = (vrx_instance_record_t){payload.byte_offset + i * 64, i - i % span, i % span, 0};
	assert(records.byte_size == sizeof expected);
	check_bytes(r, device, download, records, expected);
	for (unsigned i = 0; i < N; i++)
		assert(pixels[4 * ((SIDE - 1 - i / 400) * SIDE + i % 400) + 1] == (uint8_t)(scene[i].m[4] * 255 + 0.5f));
	assert(fwrite(pixels, 1, IMAGE, file) == IMAGE);
}

static Frame frame(FILE *file)
{
	uint64_t before = SDL_GetTicksNS();
	if (updates)
		advance();
	memset(vrx_graph_ns, 0, sizeof vrx_graph_ns);
	slot_wait      = 0;
	uint64_t start = SDL_GetTicksNS();
	assert(vrx_renderer_begin_graph(r, color));
	vrx_encoder_t e    = vrx_renderer_encoder(r, 0);
	unsigned      slot = r->backend.ring.frame_index;
	assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = vertices, .count = 3, .stride = 8, .origin = VRX_IMPORTED_INITIALIZED}));
	assert(vrx_graph_indices(e, 2, (vrx_buffer_slice_t){indices, 0, 6}, VRX_INDEX_U16, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_texture(e, 4, sample));
	assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .color = {.output = 5, .clear = {0, 0, 1, 1}}}));
	assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 5));
	if (!strategy) {
		void *data = vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, N, layout});
		assert(data);
		memcpy(data, scene, BYTES);
	} else if (strategy == 1) {
		assert(vrx_graph_table(e, 3, tables[slot], VRX_PRODUCED));
		void *data = vrx_graph_alloc(e, 6, &(vrx_allocation_t){VRX_ALLOC_STORAGE, N, {0, 64, 64}});
		assert(data);
		memcpy(data, scene, BYTES);
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 2, .source = 6, .destination = 3}));
	} else if (strategy >= 3) {
		if (!vrx_graph_update_table(e, &(vrx_table_update_t){.table = tables[slot], .output = 3, .prior = 7, .staging = 6, .first = 2, .count = N, .page = strategy == 4 ? 8 : strategy == 5 ? 64 :
		                                                                                                                                                                                       1,
		                               .revision = step,
		                               .edited   = edited,
		                               .records  = scene,
		                               .scatter  = scatter})) {
			fprintf(stderr, "update %s %s\n", SDL_GetError(), vrx_logical_error());
			abort();
		}
		if (step == 5 && rate == 1)
			assert(useful == 1274);
	} else {
		assert(vrx_graph_table(e, 3, tables[slot], VRX_IMPORTED_INITIALIZED));
	}
	for (unsigned j = 0; j < N; j += span) {
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
		                                 .id = 1, .bindings = {.pipeline = pipeline, .material = paint, .sequence = j, .samples = (vrx_version_id_t[]){4, 4}, .sample_count = 2}, .mesh = {1, 2}, .instances = 3, .instance_range = {j, span}, .generation = !!strategy, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS}));
	}
	uint64_t recorded = SDL_GetTicksNS();
	if (!vrx_renderer_compile(r)) {
		fprintf(stderr, "%s %s\n", SDL_GetError(), vrx_logical_error());
		abort();
	}
	vrx_version_t      v;
	vrx_buffer_slice_t records;
	if (audit && !strategy)
		assert(vrx_renderer_upload_version(r, 0, 3, &v));
	if (audit)
		records = record_slice(r);
	uint64_t compiled = SDL_GetTicksNS();
	assert(vrx_renderer_submit(r));
	uint64_t submitted = SDL_GetTicksNS();
	if (audit)
		inspect(file, strategy ? (vrx_buffer_slice_t){tables[slot], 0, BYTES} : v.extent.buffer, records);
	return (Frame){recorded - start, submitted - compiled, submitted - start, vrx_graph_ns[0], vrx_graph_ns[1], vrx_graph_ns[2], useful * 64, vrx_renderer_stats(r), start - before, slot_wait, slot};
}

int main(int argc, char **argv)
{
	assert(argc == 6 || argc == 8 || argc == 9);
	if (argc >= 8) {
		updates = true;
		pattern = atoi(argv[6]);
		rate    = atoi(argv[7]);
	}
	strategy       = atoi(argv[2]);
	span           = atoi(argv[3]);
	unsigned count = atoi(argv[4]);
	audit          = !count;
	assert(span && !(N % span) && count <= 1000);
	FILE *file = audit ? fopen(argv[5], "wb") : NULL;
	assert(!audit || file);
	uint64_t cold = SDL_GetTicksNS();
	open_scene(atoi(argv[1]));
	uint64_t base = SDL_GetTicksNS();
	if (strategy)
		for (unsigned i = 0; i < 3; i++)
			assert(vrx_renderer_table(r, &(vrx_table_desc_t){layout, N, generations}, scene, &tables[i]));
	uint64_t setup = SDL_GetTicksNS();
	printf("base=%" PRIu64 " setup=%" PRIu64 " retained=%u\n", base - cold, setup - base, strategy ? 3 * (BYTES + 4 * N) : 0);
	unsigned warm = argc == 9 ? atoi(argv[8]) : 6;
	assert(warm && (audit || warm == 6));
	for (unsigned i = 0; i < warm; i++)
		frame(file);
	if (audit)
		assert(!fclose(file));
	else
		for (unsigned pass = 0; pass < 2; pass++) {
			Frame samples[1000];
			drain();
			uint64_t start = SDL_GetTicksNS(), process = cpu();
			for (unsigned i = 0; i < count; i++) {
				samples[i] = frame(NULL);
				if (pass) {
					uint64_t t = SDL_GetTicksNS();
					drain();
					samples[i].wall += SDL_GetTicksNS() - t;
				}
			}
			uint64_t submitted = SDL_GetTicksNS();
			drain();
			uint64_t elapsed = SDL_GetTicksNS() - start;
			process          = cpu() - process;
			printf("drained=%u elapsed=%" PRIu64 " cpu=%" PRIu64 " drain=%" PRIu64 "\n", pass, elapsed, process, start + elapsed - submitted);
			for (unsigned i = 0; i < count; i++) {
				Frame               f = samples[i];
				vrx_compile_stats_t c = f.stats.compile;
				printf("frame=%u wall=%" PRIu64 " record=%" PRIu64 " compile=%" PRIu64 " instance=%" PRIu64 " submit=%" PRIu64 " peak=%" PRIu64 " draws=%u bytes=%" PRIu64 " copies=%u useful=%u index=%" PRIu64 " coverage=%" PRIu64 " overlap=%" PRIu64 " prepare=%" PRIu64 " wait=%" PRIu64 " t1=%" PRIu64 " t2=%zu slot=%u\n", i, f.wall, f.record, c.compile_ns, c.instance_ns, f.submit, c.peak_bytes, c.emitted_draws, c.transferred_bytes, c.emitted_copies, f.useful, f.index, f.coverage, f.overlap, f.prepare, f.wait, c.t1_bytes, f.stats.command_bytes, f.slot);
			}
		}
	if (!audit)
		printf("peak_vk=%" PRIu64 " live_vk=%" PRIu64 "\n", peak_device_bytes(), retained_device_bytes());
	close_scene();
}
