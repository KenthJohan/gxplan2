/* Offscreen controls for the real SDL backend. Read back outside the
 * measured series, with the same render pass even in the no-copy case. */
#include <vrx.h>
#include "../apps/demo1/src/pipelines.h"
#include "../vendor/vrx/src/resources/registry.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 800,
	HEIGHT   = 600,
	PIXELS   = WIDTH * HEIGHT,
	SIDE     = 64,
	DRAWS    = SIDE * SIDE,
	WRITES   = 8192,
	MIB      = 1024 * 1024,
	SAMPLES  = 101,
	WARMUP   = 3 };
typedef enum { UNIQUE,
	BATCHED,
	PHASES,
	CONTIGUOUS,
	FRAGMENTED,
	INTERLEAVED,
	BULK } kind_t;
typedef struct {
	const char *name;
	kind_t      kind;
	uint32_t    bytes;
} scene_t;

static const scene_t scenes[] = {
{"unique", UNIQUE, 0},
{"batched", BATCHED, 0},
{"phases", PHASES, 0},
{"uploads", CONTIGUOUS, 0},
{"fragmented", FRAGMENTED, 0},
{"interleaved", INTERLEAVED, 0},
{"no_copy", BULK, 0},
{"1MiB", BULK, MIB},
{"4MiB", BULK, 4 * MIB},
{"16MiB", BULK, 16 * MIB},
{"32MiB", BULK, 32 * MIB},
{"64MiB", BULK, 64 * MIB},
};

#define CHECK(expr)                                                                                \
	do {                                                                                           \
		if (!(expr)) {                                                                             \
			fprintf(stderr, "%s:%d: %s failed (%s)\n", __FILE__, __LINE__, #expr, SDL_GetError()); \
			exit(1);                                                                               \
		}                                                                                          \
	} while (0)

/* Keep geometry, vertex traffic and visible output equal. Only the selected
 * slices and phase boundaries change between draw controls. */
static void draw_grid(kind_t kind, vrx_frame_t *frame, vrx_t2_sdlgpu_t *backend)
{
	const vertex_t triangle[] = {
	{{0, -0.8f}, {1, 0, 0}},
	{{0.8f, 0.8f}, {0, 1, 0}},
	{{-0.8f, 0.8f}, {0, 0, 1}},
	};
	const uint16_t    indices[] = {0, 1, 2};
	vrx_gring_slice_t v, i, m;
	CHECK(vrx_gring_alloc(&backend->ring, VRX_BUFFER_VERTEX, DRAWS * sizeof(triangle), 4, &v));
	CHECK(vrx_gring_alloc(&backend->ring, VRX_BUFFER_INDEX, DRAWS * sizeof(indices), 4, &i));
	CHECK(vrx_transforms_alloc(&backend->transforms, DRAWS, &m));
	vrx_encoder_t encoder = vrx_frame_encoder(frame, 0);
	for (unsigned j = 0; j < DRAWS; ++j) {
		memcpy((uint8_t *)v.cpu_ptr + j * sizeof(triangle), triangle, sizeof(triangle));
		memcpy((uint8_t *)i.cpu_ptr + j * sizeof(indices), indices, sizeof(indices));
		float matrix[16] = {[0] = 1.f / SIDE, [5] = 1.f / SIDE, [10] = 1, [15] = 1, [12] = (2.f * (j % SIDE) + 1) / SIDE - 1, [13] = (2.f * (j / SIDE) + 1) / SIDE - 1};
		memcpy((uint8_t *)m.cpu_ptr + j * sizeof(matrix), matrix, sizeof(matrix));
		unsigned           mesh = kind == UNIQUE ? j : 0;
		vrx_gcmd_indexed_t draw = {
		.geometry = {
		.vertices      = {v.destination.buffer, v.destination.byte_offset + mesh * sizeof(triangle), sizeof(triangle)},
		.indices       = {i.destination.buffer, i.destination.byte_offset + mesh * sizeof(indices), sizeof(indices)},
		.vertex_stride = sizeof(vertex_t),
		.index_format  = VRX_INDEX_U16,
		.count         = 3},
		.transforms     = {m.destination.buffer, m.destination.byte_offset + j * sizeof(matrix), sizeof(matrix)},
		.instance_count = 1,
		.flags          = VRX_GCMD_INDEXED_BATCHABLE,
		};
		vrx_draw_t meta = {.sequence = j, .phase = kind == PHASES ? j % 4 : 0};
		CHECK(vrx_encoder_indexed(encoder, meta, &draw));
	}
}

static void upload(const scene_t *s, vrx_gring_allocator_t *ring, uint8_t seed)
{
	vrx_gring_slice_t slice;
	if (s->kind == BULK) {
		if (s->bytes) {
			CHECK(vrx_gring_alloc(ring, VRX_BUFFER_STORAGE, s->bytes, 4, &slice));
			memset(slice.cpu_ptr, seed, s->bytes);
		}
		return;
	}
	for (unsigned j = 0; j < WRITES; ++j) {
		bool vertex = s->kind == INTERLEAVED && j % 2;
		CHECK(vrx_gring_alloc(ring, vertex ? VRX_BUFFER_VERTEX : VRX_BUFFER_STORAGE, 5, s->kind == FRAGMENTED ? 16 : 8, &slice));
		memset(slice.cpu_ptr, j + seed, 5);
	}
}

/* Read the submitted slot before reuse. Only this test needs native access
 * to the private frame buffers. Pack storage before vertex for comparison. */
static void download_buffer(vrx_t2_sdlgpu_t *backend, SDL_GPUCopyPass *pass, SDL_GPUTransferBuffer *download,
vrx_frame_arena_t arena, uint32_t bytes, uint32_t offset)
{
	vrx_gring_allocator_t        *ring   = &backend->ring;
	vrx_upload_plan_t            *plan   = ring->uploads;
	SDL_GPUBufferRegion           region = {vrx_registry_native(backend->resources, plan->buffers[arena]),
	          ring->frame_index * vrx_frame_capacity(&plan->limits, arena), bytes};
	SDL_GPUTransferBufferLocation dst    = {download, offset};
	SDL_DownloadFromGPUBuffer(pass, &region, &dst);
}

static void verify(const scene_t *s, SDL_GPUDevice *device, vrx_t2_sdlgpu_t *backend,
SDL_GPUTransferBuffer *download, uint32_t *reference, bool first, uint8_t seed)
{
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	bool image = s->kind <= PHASES || (s->kind == BULK && !s->bytes);
	if (image) {
		SDL_GPUTextureRegion       src = {.texture = backend->offscreen_target, .w = WIDTH, .h = HEIGHT, .d = 1};
		SDL_GPUTextureTransferInfo dst = {.transfer_buffer = download};
		SDL_DownloadFromGPUTexture(pass, &src, &dst);
	} else if (s->kind == INTERLEAVED) {
		download_buffer(backend, pass, download, VRX_FRAME_STORAGE, WRITES * 4, 0);
		download_buffer(backend, pass, download, VRX_FRAME_VERTEX, WRITES * 4, WRITES * 4);
	} else {
		uint32_t bytes = s->kind == BULK ? s->bytes : WRITES * (s->kind == FRAGMENTED ? 16 : 8);
		download_buffer(backend, pass, download, VRX_FRAME_STORAGE, bytes, 0);
	}
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const uint8_t *data = SDL_MapGPUTransferBuffer(device, download, false);
	CHECK(data);
	if (image) {
		const uint32_t *pixels = (const uint32_t *)data;
		if (s->kind == BULK) {
			for (unsigned j = 0; j < PIXELS; ++j)
				CHECK(pixels[j] == pixels[0]);
		} else {
			for (unsigned j = 0; j < DRAWS; ++j) {
				unsigned x = (2 * (j % SIDE) + 1) * WIDTH / (2 * SIDE), y = (2 * (j / SIDE) + 1) * HEIGHT / (2 * SIDE);
				CHECK(pixels[y * WIDTH + x] != pixels[0]);
			}
		}
		if (first)
			memcpy(reference, data, PIXELS * 4);
		else
			CHECK(!memcmp(reference, data, PIXELS * 4));
	} else if (s->kind == BULK) {
		for (unsigned j = 0; j < s->bytes; ++j)
			CHECK(data[j] == seed);
	} else {
		for (unsigned j = 0; j < WRITES; ++j) {
			unsigned offset = s->kind == INTERLEAVED ? (j % 2) * WRITES * 4 + (j / 2) * 8 : j * (s->kind == FRAGMENTED ? 16 : 8);
			for (unsigned b = 0; b < 8; ++b)
				CHECK(data[offset + b] == (b < 5 ? (uint8_t)(j + seed) : 0));
		}
	}
	SDL_UnmapGPUTransferBuffer(device, download);
}

int main(void)
{
	CHECK(SDL_Init(SDL_INIT_VIDEO));
	SDL_Window    *window = SDL_CreateWindow("VRX GPU controls", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	CHECK(window && device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUGraphicsPipeline *pipelines[2];
	CHECK(create_pipelines(device, window, pipelines));
	SDL_GPUTextureCreateInfo        color     = {.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GetGPUSwapchainTextureFormat(device, window), .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1};
	SDL_GPUTexture                 *target    = SDL_CreateGPUTexture(device, &color);
	SDL_GPUTransferBufferCreateInfo transfer  = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 64 * MIB};
	SDL_GPUTransferBuffer          *download  = SDL_CreateGPUTransferBuffer(device, &transfer);
	uint32_t                       *reference = malloc(PIXELS * 4);
	CHECK(target && download && reference);
	vrx_sdlgpu_material_t material = {0};
	vrx_frame_t           frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, DRAWS, DRAWS * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	unsigned number = 0;
	for (unsigned i = 0; i < SDL_arraysize(scenes); ++i) {
		const scene_t     *s = scenes + i;
		vrx_t2_sdlgpu_t    backend;
		uint32_t           capacity = s->kind == BULK ? 64 * MIB : MIB;
		vrx_frame_limits_t limits   = {capacity, MIB, MIB, capacity, WRITES};
		CHECK(vrx_t2_sdlgpu_init(&backend, device, window, &limits));
		backend.pipelines               = pipelines;
		backend.pipeline_count          = 2;
		backend.materials               = &material;
		backend.material_count          = 1;
		backend.offscreen_target        = target;
		const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}};
		const vrx_pass_desc_t  pass     = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}},
		     .phases                              = phases,
		     .phase_count                         = s->kind == PHASES ? 4 : 1};
		const vrx_frame_desc_t desc     = {&pass, 1};
		/* Two correctness frames, then fill every fenced slot before sampling. */
		for (int n = -WARMUP - 2; n < SAMPLES; ++n) {
			bool    ref  = n == -WARMUP - 2;
			uint8_t seed = n < -WARMUP ? 7 : (uint8_t)(n + 11);
			CHECK(vrx_t2_sdlgpu_begin(&backend));
			CHECK(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc));
			if (s->kind <= PHASES)
				draw_grid(s->kind, &frame, &backend);
			else
				upload(s, &backend.ring, seed);
			CHECK(vrx_frame_compile(&frame, &list, ref ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
			CHECK(vrx_t2_sdlgpu_submit(&backend, &list));
			const vrx_compile_stats_t *t = &list.stats;
			if (s->kind <= PHASES) {
				unsigned draws = ref || s->kind == UNIQUE ? DRAWS : s->kind == PHASES ? 4 :
				                                                                        1;
				CHECK(t->emitted_draws == draws && t->instances == DRAWS && t->transferred_bytes == 146 * DRAWS);
				CHECK(t->emitted_copies == (ref ? DRAWS + 3 : 3));
			} else if (s->kind == BULK) {
				CHECK(!t->emitted_draws && t->emitted_copies == (s->bytes != 0) && t->transferred_bytes == s->bytes);
			} else {
				CHECK(!t->emitted_draws && t->emitted_copies == (ref || s->kind != CONTIGUOUS ? WRITES : 1));
				CHECK(t->useful_bytes == 5 * WRITES && t->transferred_bytes == 8 * WRITES);
			}
			if (n < -WARMUP || n == SAMPLES - 1)
				verify(s, device, &backend, download, reference, ref, seed);
			printf("frame=%u scene=%s sample=%d input=%u draws=%u instances=%" PRIu64 " requests=%u copies=%u useful_B=%" PRIu64
			       " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu compile_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
			++number, s->name, n, t->input_draws, t->emitted_draws, t->instances, t->requested_copies, t->emitted_copies,
			t->useful_bytes, t->transferred_bytes, t->peak_bytes, t->t1_bytes, list.head, t->compile_ns, backend.cpu_frame_ns);
		}
		CHECK(vrx_t2_sdlgpu_fini(&backend));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	free(reference);
	SDL_ReleaseGPUTransferBuffer(device, download);
	SDL_ReleaseGPUTexture(device, target);
	for (unsigned i = 0; i < SDL_arraysize(pipelines); ++i)
		SDL_ReleaseGPUGraphicsPipeline(device, pipelines[i]);
	SDL_ReleaseWindowFromGPUDevice(device, window);
	SDL_DestroyGPUDevice(device);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}
