/* Offscreen draw scaling. The backend retains ownership of every fence. */
#include <vrx.h>
#include "../vendor/vrx/src/backend/sdlgpu/internal.h"
#include "../apps/demo1/src/pipelines.h"
#include "vrx_upload_times.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH  = 800,
	HEIGHT    = 600,
	PIXELS    = WIDTH * HEIGHT,
	MATERIALS = 256,
	MAX_INPUT = 100000,
	WARMUP    = 3,
	SAMPLES   = 101,
	CHECKS    = 2 };
typedef enum { IDENTICAL,
	UNIQUE,
	MATERIAL,
	MIXED,
	PHASES } scene_t;
static const char *names[] = {"identical", "unique", "materials", "mixed", "phases"};
typedef struct {
	unsigned cols, rows;
} grid_t;
static const grid_t grids[] = {{40, 25}, {125, 80}, {250, 200}, {400, 250}};

upload_times_t upload_times;
typedef struct {
	vrx_compile_stats_t stats;
	size_t              t2;
	upload_times_t      backend;
	uint64_t            prepare, record, compile, cpu, completion_wait, latency, interval;
} sample_t;

#define CHECK(expr)                                                                                \
	do {                                                                                           \
		if (!(expr)) {                                                                             \
			fprintf(stderr, "%s:%d: %s failed (%s)\n", __FILE__, __LINE__, #expr, SDL_GetError()); \
			exit(1);                                                                               \
		}                                                                                          \
	} while (0)

static SDL_GPUGraphicsPipeline *pipeline(SDL_GPUDevice *device, SDL_Window *window)
{
	static const uint32_t fragment_code[] =
#include "scaling_spv.h"
	;
	SDL_GPUShaderCreateInfo info = {
	.code_size = sizeof(triangle_vert), .code = (const Uint8 *)triangle_vert, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = 2, .num_uniform_buffers = 1};
	SDL_GPUShader *vs = SDL_CreateGPUShader(device, &info);
	CHECK(vs);
	info = (SDL_GPUShaderCreateInfo){
	.code_size = sizeof(fragment_code), .code = (const Uint8 *)fragment_code, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT, .num_samplers = 1};
	SDL_GPUShader *fs = SDL_CreateGPUShader(device, &info);
	CHECK(fs);
	SDL_GPUGraphicsPipeline *p = create_triangle_pipeline(device, window, vs, fs);
	CHECK(p);
	SDL_ReleaseGPUShader(device, fs);
	SDL_ReleaseGPUShader(device, vs);
	return p;
}

/* The green channel identifies the bound texture even on BGRA targets. */
static void create_materials(SDL_GPUDevice *device, SDL_GPUTextureSamplerBinding *pairs, vrx_sdlgpu_material_t *materials)
{
	SDL_GPUSampler        *sampler = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){0});
	SDL_GPUTransferBuffer *src     = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){
	                                                                     .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 4 * MATERIALS});
	CHECK(sampler && src);
	uint32_t *pixels = SDL_MapGPUTransferBuffer(device, src, false);
	CHECK(pixels);
	for (unsigned j = 0; j < MATERIALS; j++)
		pixels[j] = 0xff000000u | (j << 8);
	SDL_UnmapGPUTransferBuffer(device, src);
	for (unsigned j = 0; j < MATERIALS; j++) {
		SDL_GPUTexture *tex = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
		                                                   .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = 1, .height = 1, .layer_count_or_depth = 1, .num_levels = 1});
		CHECK(tex);
		pairs[j]     = (SDL_GPUTextureSamplerBinding){tex, sampler};
		materials[j] = (vrx_sdlgpu_material_t){pairs + j, 1};
	}
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	for (unsigned j = 0; j < MATERIALS; j++)
		SDL_UploadToGPUTexture(pass, &(SDL_GPUTextureTransferInfo){.transfer_buffer = src, .offset = 4 * j},
		&(SDL_GPUTextureRegion){.texture = pairs[j].texture, .w = 1, .h = 1, .d = 1}, false);
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	SDL_ReleaseGPUTransferBuffer(device, src);
}

static unsigned material_id(scene_t scene, unsigned j)
{
	return scene == MATERIAL || scene == MIXED ? (j * 2654435761u) >> 24 : 0;
}

static unsigned mesh_id(scene_t scene, unsigned j)
{
	return scene == UNIQUE || (scene == MIXED && j % 10 == 9) ? j : 0;
}

/* Place every triangle over a distinct pixel center, even at 100k. */
static unsigned center(unsigned pos, unsigned cells, unsigned extent)
{
	return (2 * pos + 1) * extent / (2 * cells);
}

static uint32_t shade(unsigned mesh)
{
	return 1 + mesh % 255;
}

static void prepare(vrx_t2_sdlgpu_t *b, grid_t grid, vrx_gring_slice_t *v, vrx_gring_slice_t *i, vrx_gring_slice_t *m)
{
	unsigned n = grid.cols * grid.rows;
	CHECK(vrx_gring_alloc(&b->ring, VRX_BUFFER_VERTEX, n * 3 * sizeof(vertex_t), 4, v));
	CHECK(vrx_gring_alloc(&b->ring, VRX_BUFFER_INDEX, n * 6, 4, i));
	CHECK(vrx_transforms_alloc(&b->transforms, n, m));
	for (unsigned j = 0; j < n; j++) {
		float    c          = shade(j) / 255.f;
		vertex_t triangle[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
		unsigned x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
		float    matrix[16] = {[0] = 1.f / grid.cols, [5] = 1.f / grid.rows, [10] = 1, [15] = 1, [12] = (2.f * x + 1) / WIDTH - 1, [13] = 1 - (2.f * y + 1) / HEIGHT};
		memcpy((vertex_t *)v->cpu_ptr + 3 * j, triangle, sizeof(triangle));
		memcpy((uint16_t *)i->cpu_ptr + 3 * j, (uint16_t[]){0, 1, 2}, 6);
		memcpy((float *)m->cpu_ptr + 16 * j, matrix, sizeof(matrix));
	}
}

static void record(vrx_encoder_t encoder, scene_t scene, unsigned n, vrx_buffer_slice_t v, vrx_buffer_slice_t i, vrx_buffer_slice_t m)
{
	for (unsigned j = 0; j < n; j++) {
		unsigned           mesh = mesh_id(scene, j);
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v.buffer, v.byte_offset + mesh * 60, 60}, .indices = {i.buffer, i.byte_offset + mesh * 6, 6}, .vertex_stride = sizeof(vertex_t), .index_format = VRX_INDEX_U16, .count = 3},
		.transforms     = {m.buffer, m.byte_offset + j * 64, 64},
		.instance_count = 1,
		.flags          = VRX_GCMD_INDEXED_BATCHABLE};
		vrx_draw_t meta = {.sequence = j, .phase = scene == PHASES ? j % 4 : 0, .material = material_id(scene, j)};
		CHECK(vrx_encoder_indexed(encoder, meta, &draw));
	}
}

static void verify(SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
scene_t scene, grid_t grid, bool reference)
{
	static uint32_t       expected[PIXELS];
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = target, .w = WIDTH, .h = HEIGHT, .d = 1},
	&(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const uint32_t *pixels = SDL_MapGPUTransferBuffer(device, download, false);
	CHECK(pixels);
	for (unsigned j = 0; j < grid.cols * grid.rows; j++) {
		unsigned x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
		uint32_t color = 0xff000000u | (material_id(scene, j) << 8) | (shade(mesh_id(scene, j)) * 0x10001u);
		if (pixels[y * WIDTH + x] != color) {
			fprintf(stderr, "%s input %u at %u,%u expected %08x got %08x\n", names[scene], j, x, y, color, pixels[y * WIDTH + x]);
			exit(1);
		}
	}
	if (reference)
		memcpy(expected, pixels, sizeof(expected));
	else
		CHECK(!memcmp(expected, pixels, sizeof(expected)));
	SDL_UnmapGPUTransferBuffer(device, download);
}

static void report(const sample_t *s, unsigned frame, scene_t scene, int n, bool latency)
{
	const vrx_compile_stats_t *t = &s->stats;
	printf("frame=%u scene=%s mode=%s sample=%d input=%u draws=%u instances=%" PRIu64 " materials=%u samplers=%" PRIu64
	       " requests=%u copies=%u useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu"
	       " prepare_ns=%" PRIu64 " record_ns=%" PRIu64 " compile_ns=%" PRIu64 " cpu_ns=%" PRIu64
	       " wait_ns=%" PRIu64 " validation_ns=%" PRIu64 " replay_ns=%" PRIu64 " submit_ns=%" PRIu64
	       " completion_wait_ns=%" PRIu64 " latency_ns=%" PRIu64 " interval_ns=%" PRIu64 "\n",
	frame, names[scene], latency ? "latency" : "throughput", n, t->input_draws, t->emitted_draws, t->instances,
	t->material_changes, t->sampler_changes, t->requested_copies, t->emitted_copies, t->useful_bytes, t->transferred_bytes,
	t->peak_bytes, t->t1_bytes, s->t2, s->prepare, s->record, s->compile, s->cpu,
	s->backend.wait, s->backend.validate, s->backend.replay, s->backend.submit, s->completion_wait, s->latency, s->interval);
}

static void measure(SDL_GPUDevice *device, vrx_t2_sdlgpu_t *b, SDL_GPUTransferBuffer *download, vrx_frame_t *frame,
vrx_t2cmd_list_t *list, scene_t scene, grid_t grid, bool latency, unsigned *number)
{
	const vrx_phase_desc_t phases[]                           = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}};
	const vrx_pass_desc_t  pass                               = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}},
	                               .phases                              = phases,
	                               .phase_count                         = scene == PHASES ? 4 : 1};
	const vrx_frame_desc_t desc                               = {&pass, 1};
	unsigned               inputs                             = grid.cols * grid.rows;
	sample_t               results[CHECKS + WARMUP + SAMPLES] = {0};
	uint64_t               previous                           = 0;
	for (unsigned k = 0; k < SDL_arraysize(results); k++) {
		sample_t *s    = results + k;
		upload_times   = (upload_times_t){0};
		uint64_t start = SDL_GetTicksNS();
		CHECK(vrx_t2_sdlgpu_begin(b));
		CHECK(vrx_frame_begin(frame, b->resources, &b->transforms, &desc));
		vrx_gring_slice_t v, i, m;
		uint64_t          begin = SDL_GetTicksNS();
		prepare(b, grid, &v, &i, &m);
		uint64_t ready = SDL_GetTicksNS();
		record(vrx_frame_encoder(frame, 0), scene, inputs, v.destination, i.destination, m.destination);
		uint64_t recorded = SDL_GetTicksNS();
		CHECK(vrx_frame_compile(frame, list, k == 0 ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
		uint64_t compiled = SDL_GetTicksNS();
		CHECK(vrx_t2_sdlgpu_submit(b, list));
		uint64_t submitted = SDL_GetTicksNS();
		s->backend         = upload_times;
		if (latency) {
			CHECK(SDL_WaitForGPUFences(device, true, &b->state->fences[b->ring.frame_index], 1));
			uint64_t done      = SDL_GetTicksNS();
			s->latency         = done - start;
			s->completion_wait = upload_times.wait;
		} else if (k >= CHECKS + WARMUP) {
			s->interval = submitted - previous;
		}
		previous   = submitted;
		s->prepare = ready - begin;
		s->record  = recorded - ready;
		s->compile = compiled - recorded;
		s->cpu     = b->cpu_frame_ns;
		s->stats   = list->stats;
		s->t2      = list->head;
		CHECK(s->stats.input_draws == inputs && s->stats.instances == inputs);
		CHECK(s->stats.useful_bytes == 146 * inputs && s->stats.transferred_bytes == 146 * inputs);
		CHECK(s->stats.requested_copies == s->stats.emitted_draws + 3);
		CHECK(s->stats.emitted_copies == (k ? 3 : inputs + 3));
		if (k < CHECKS || k == SDL_arraysize(results) - 1)
			verify(device, b->offscreen_target, download, scene, grid, k == 0);
	}
	for (int n = -CHECKS - WARMUP; n < SAMPLES; n++)
		report(results + (n + CHECKS + WARMUP), ++*number, scene, n, latency);
}

int main(int argc, char **argv)
{
	CHECK(argc == 2 && (!strcmp(argv[1], "latency") || !strcmp(argv[1], "throughput")));
	bool latency = !strcmp(argv[1], "latency");
	CHECK(SDL_Init(SDL_INIT_VIDEO));
	SDL_Window    *window = SDL_CreateWindow("VRX GPU scaling", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	CHECK(window && device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
	CHECK(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
	SDL_GPUTexture        *target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
	                                                               .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1});
	SDL_GPUTransferBuffer *download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){
	                                                                      .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = PIXELS * 4});
	CHECK(target && download);
	SDL_GPUGraphicsPipeline     *p = pipeline(device, window);
	SDL_GPUTextureSamplerBinding pairs[MATERIALS];
	vrx_sdlgpu_material_t        materials[MATERIALS];
	create_materials(device, pairs, materials);
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, MAX_INPUT, MAX_INPUT * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_t2_sdlgpu_t b;
	enum { MIB = 1024 * 1024 };
	const vrx_frame_limits_t limits = {15 * MIB, 6 * MIB, MIB, 8 * MIB, MAX_INPUT + 3};
	CHECK(vrx_t2_sdlgpu_init(&b, device, window, &limits));
	b.pipelines        = &p;
	b.pipeline_count   = 1;
	b.materials        = materials;
	b.material_count   = MATERIALS;
	b.offscreen_target = target;
	unsigned number    = 0;
	for (unsigned g = 0; g < SDL_arraysize(grids); g++)
		for (unsigned j = 0; j < SDL_arraysize(names); j++)
			measure(device, &b, download, &frame, &list, j, grids[g], latency, &number);
	CHECK(vrx_t2_sdlgpu_fini(&b));
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	SDL_ReleaseGPUGraphicsPipeline(device, p);
	for (unsigned j = 0; j < MATERIALS; j++)
		SDL_ReleaseGPUTexture(device, pairs[j].texture);
	SDL_ReleaseGPUSampler(device, pairs[0].sampler);
	SDL_ReleaseGPUTransferBuffer(device, download);
	SDL_ReleaseGPUTexture(device, target);
	SDL_ReleaseWindowFromGPUDevice(device, window);
	SDL_DestroyGPUDevice(device);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}
