/* Offscreen controls for the real SDL backend. Read back outside the
 * measured series, with the same render pass even in the no-copy case. */
#include <vrx.h>
#include "../apps/demo1/src/pipelines.h"
#include "../vendor/vrx/src/resources/registry.h"
#include "vrx_upload_times.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

upload_times_t upload_times;
static bool    grouped, bulk;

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
	BULK,
	SWEEP,
	MIXED } kind_t;
typedef struct {
	const char *name;
	kind_t      kind;
	uint32_t    size; /* Bulk bytes, sweep copies or mixed mesh groups. */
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

static const scene_t experiments[] = {
{"no_copy", BULK, 0},
{"copy_1", SWEEP, 1},
{"copy_4", SWEEP, 4},
{"copy_16", SWEEP, 16},
{"copy_64", SWEEP, 64},
{"copy_256", SWEEP, 256},
{"copy_1024", SWEEP, 1024},
{"copy_4096", SWEEP, 4096},
{"copy_8192", SWEEP, 8192},
{"uploads", CONTIGUOUS, 0},
{"fragmented", FRAGMENTED, 0},
{"interleaved", INTERLEAVED, 0},
{"mixed_4", MIXED, 4},
{"mixed_64", MIXED, 64},
{"mixed_1024", MIXED, 1024},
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
static void draw_grid(const scene_t *s, vrx_frame_t *frame, vrx_t2_sdlgpu_t *backend)
{
	kind_t   kind   = s->kind;
	unsigned chunks = kind == MIXED ? s->size : 1;
	if (grouped && kind == MIXED && chunks > 32)
		chunks = 32;
	unsigned       group      = DRAWS / chunks;
	const vertex_t triangle[] = {
	{{0, -0.8f}, {1, 0, 0}},
	{{0.8f, 0.8f}, {0, 1, 0}},
	{{-0.8f, 0.8f}, {0, 0, 1}},
	};
	const uint16_t    indices[] = {0, 1, 2};
	vrx_gring_slice_t v, i, m;
	vrx_encoder_t     encoder = vrx_frame_encoder(frame, 0);
	for (unsigned j = 0; j < DRAWS; ++j) {
		unsigned local = j % group;
		if (!local) {
			CHECK(vrx_gring_alloc(&backend->ring, VRX_BUFFER_VERTEX, group * sizeof(triangle), 4, &v));
			CHECK(vrx_gring_alloc(&backend->ring, VRX_BUFFER_INDEX, group * sizeof(indices), 4, &i));
			CHECK(vrx_transforms_alloc(&backend->transforms, group, &m));
		}
		memcpy((uint8_t *)v.cpu_ptr + local * sizeof(triangle), triangle, sizeof(triangle));
		memcpy((uint8_t *)i.cpu_ptr + local * sizeof(indices), indices, sizeof(indices));
		float matrix[16] = {[0] = 1.f / SIDE, [5] = 1.f / SIDE, [10] = 1, [15] = 1, [12] = (2.f * (j % SIDE) + 1) / SIDE - 1, [13] = (2.f * (j / SIDE) + 1) / SIDE - 1};
		memcpy((uint8_t *)m.cpu_ptr + local * sizeof(matrix), matrix, sizeof(matrix));
		unsigned           mesh = kind == UNIQUE || kind == MIXED ? local : 0;
		vrx_gcmd_indexed_t draw = {
		.geometry = {
		.vertices      = {v.destination.buffer, v.destination.byte_offset + mesh * sizeof(triangle), sizeof(triangle)},
		.indices       = {i.destination.buffer, i.destination.byte_offset + mesh * sizeof(indices), sizeof(indices)},
		.vertex_stride = sizeof(vertex_t),
		.index_format  = VRX_INDEX_U16,
		.count         = 3},
		.transforms     = {m.destination.buffer, m.destination.byte_offset + local * sizeof(matrix), sizeof(matrix)},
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
	if (s->kind == SWEEP) {
		unsigned bytes = 65536 / s->size;
		for (unsigned i = 0; i < s->size; ++i) {
			CHECK(vrx_gring_alloc(ring, VRX_BUFFER_STORAGE, bytes, 4, &slice));
			memset(slice.cpu_ptr, i + seed, bytes);
		}
		return;
	}
	if (s->kind == BULK) {
		if (s->size) {
			CHECK(vrx_gring_alloc(ring, VRX_BUFFER_STORAGE, s->size, 4, &slice));
			memset(slice.cpu_ptr, seed, s->size);
		}
		return;
	}
	if (bulk) {
		unsigned arenas = s->kind == INTERLEAVED ? 2 : 1;
		for (unsigned a = 0; a < arenas; ++a) {
			vrx_gring_block_t block;
			CHECK(vrx_gring_alloc_block(ring, a ? VRX_BUFFER_VERTEX : VRX_BUFFER_STORAGE,
			WRITES / arenas, 5, s->kind == FRAGMENTED ? 16 : 8, &block));
			for (unsigned i = 0; i < WRITES / arenas; ++i)
				memset((uint8_t *)block.first.cpu_ptr + i * block.stride, i * arenas + a + seed, 5);
		}
		return;
	}
	for (unsigned i = 0; i < WRITES; ++i) {
		/* Group each 256-write job into two runs in its original destinations. */
		unsigned j      = grouped && s->kind == INTERLEAVED ? (i & ~255u) + 2 * (i % 128) + (i % 256) / 128 : i;
		bool     vertex = s->kind == INTERLEAVED && j % 2;
		CHECK(vrx_gring_alloc(ring, vertex ? VRX_BUFFER_VERTEX : VRX_BUFFER_STORAGE, 5, s->kind == FRAGMENTED ? 16 : 8, &slice));
		memset(slice.cpu_ptr, j + seed, 5);
	}
}

/* Test the measured crossover on dense producer images. Only estimate
 * savings where each destination would collapse to one contiguous copy.
 * The runner knows the upper bound on the generated suffix. */
static bool profitable(const vrx_upload_plan_t *plan, uint32_t generated)
{
	const vrx_frame_usage_t *used   = &plan->used;
	uint64_t                 end    = ((uint64_t)used->staging + 255) & ~UINT64_C(255);
	unsigned                 active = 0;
	for (unsigned a = 0; a < VRX_FRAME_ARENAS; ++a) {
		active += used->destination[a] != 0;
		end += used->destination[a];
	}
	if (active < 2 || end + generated > plan->limits.staging_bytes)
		return false;
	uint32_t heads[VRX_FRAME_ARENAS] = {0};
	unsigned runs                    = 0;
	for (unsigned i = 0; i < used->count; ++i) {
		const vrx_upload_request_t *r = plan->requests + i;
		if (r->destination_offset % vrx_frame_capacity(&plan->limits, r->arena) != heads[r->arena])
			return false;
		heads[r->arena] += vrx_transfer_bytes(r->bytes);
		if (!i || r->arena != r[-1].arena || r->source_offset != r[-1].source_offset + vrx_transfer_bytes(r[-1].bytes))
			++runs;
	}
	return runs >= active + 64;
}

/* Experimental post-join placement, before generated tables. This runner
 * compiles each input once. Keep original spans intact and use a disjoint
 * suffix. Preserve order within each destination, even across gaps. */
static uint32_t pack_producers(vrx_gring_allocator_t *ring)
{
	/* Serial runner, fixed maximum producer count across all scenes. */
	static vrx_upload_request_t scratch[WRITES];
	vrx_upload_plan_t          *plan   = ring->uploads;
	vrx_frame_usage_t          *used   = &plan->used;
	uint32_t                    start  = (used->staging + 255) & ~255u;
	uint32_t                    cursor = start, count = 0;
	for (unsigned a = 0; a < VRX_FRAME_ARENAS; ++a) {
		uint32_t base = ring->frame_index * vrx_frame_capacity(&plan->limits, a);
		CHECK(used->destination[a] <= plan->limits.staging_bytes - cursor);
		for (unsigned j = 0; j < used->count; ++j) {
			vrx_upload_request_t r = plan->requests[j];
			if (r.arena != a)
				continue;
			uint32_t dst = cursor + (r.destination_offset - base);
			memcpy(ring->mapped_base + dst, ring->mapped_base + r.source_offset, vrx_transfer_bytes(r.bytes));
			r.source_offset  = dst;
			scratch[count++] = r;
		}
		cursor += used->destination[a];
	}
	CHECK(count == used->count);
	memcpy(plan->requests, scratch, count * sizeof(*scratch));
	used->staging = cursor;
	return count * sizeof(*scratch);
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

/* Initialize real destination gaps in all slots before any measured work. */
static void prime(vrx_t2_sdlgpu_t *b, SDL_GPUDevice *device)
{
	SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 16 * WRITES};
	SDL_GPUTransferBuffer          *src  = SDL_CreateGPUTransferBuffer(device, &info);
	CHECK(src);
	void *mapped = SDL_MapGPUTransferBuffer(device, src, false);
	CHECK(mapped);
	memset(mapped, 0xcd, info.size);
	SDL_UnmapGPUTransferBuffer(device, src);
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	vrx_upload_plan_t *plan   = b->ring.uploads;
	SDL_GPUBuffer     *buffer = vrx_registry_native(b->resources, plan->buffers[VRX_FRAME_STORAGE]);
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		SDL_GPUBufferRegion dst = {buffer, i * plan->limits.storage_bytes, info.size};
		SDL_UploadToGPUBuffer(pass, &(SDL_GPUTransferBufferLocation){src, 0}, &dst, false);
	}
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	SDL_ReleaseGPUTransferBuffer(device, src);
}

static void verify(const scene_t *s, SDL_GPUDevice *device, vrx_t2_sdlgpu_t *backend,
SDL_GPUTransferBuffer *download, uint32_t *reference, bool first, uint8_t seed)
{
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	bool image = s->kind == MIXED || s->kind <= PHASES || (s->kind == BULK && !s->size);
	if (image) {
		SDL_GPUTextureRegion       src = {.texture = backend->offscreen_target, .w = WIDTH, .h = HEIGHT, .d = 1};
		SDL_GPUTextureTransferInfo dst = {.transfer_buffer = download};
		SDL_DownloadFromGPUTexture(pass, &src, &dst);
		if (s->kind == MIXED) {
			download_buffer(backend, pass, download, VRX_FRAME_VERTEX, 60 * DRAWS, PIXELS * 4);
			download_buffer(backend, pass, download, VRX_FRAME_INDEX, 6 * DRAWS, PIXELS * 4 + 60 * DRAWS);
			download_buffer(backend, pass, download, VRX_FRAME_STORAGE, 80 * DRAWS, PIXELS * 4 + 66 * DRAWS);
		}
	} else if (s->kind == INTERLEAVED) {
		download_buffer(backend, pass, download, VRX_FRAME_STORAGE, WRITES * 4, 0);
		download_buffer(backend, pass, download, VRX_FRAME_VERTEX, WRITES * 4, WRITES * 4);
	} else {
		uint32_t bytes = s->kind == BULK ? s->size : WRITES * (s->kind == FRAGMENTED ? 16 : 8);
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
		unsigned compare = PIXELS * 4;
		if (s->kind == MIXED) {
			compare += 146 * DRAWS;
			/* Absolute matrix indices include the slot. Check and normalize. */
			const uint32_t *records = (const uint32_t *)(data + compare - 16 * DRAWS);
			for (unsigned j = 0; j < DRAWS; ++j) {
				CHECK(records[4 * j] == backend->ring.frame_index * backend->transforms.capacity + j);
				CHECK(!(records[4 * j + 1] | records[4 * j + 2] | records[4 * j + 3]));
			}
			compare -= 16 * DRAWS;
		}
		if (first)
			memcpy(reference, data, compare);
		else
			CHECK(!memcmp(reference, data, compare));
	} else if (s->kind == SWEEP) {
		for (unsigned j = 0; j < 65536; ++j)
			CHECK(data[j] == (uint8_t)(seed + j / (65536 / s->size)));
	} else if (s->kind == BULK) {
		for (unsigned j = 0; j < s->size; ++j)
			CHECK(data[j] == seed);
	} else {
		for (unsigned j = 0; j < WRITES; ++j) {
			unsigned offset = s->kind == INTERLEAVED ? (j % 2) * WRITES * 4 + (j / 2) * 8 : j * (s->kind == FRAGMENTED ? 16 : 8);
			if (s->kind == FRAGMENTED)
				for (unsigned b = 8; b < 16; ++b)
					CHECK(data[offset + b] == 0xcd);
			for (unsigned b = 0; b < 8; ++b)
				CHECK(data[offset + b] == (b < 5 ? (uint8_t)(j + seed) : 0));
		}
	}
	SDL_UnmapGPUTransferBuffer(device, download);
}

int main(int argc, char **argv)
{
	bool experiment = argc == 2 && !strcmp(argv[1], "--uploads");
	CHECK(experiment || argc == 1);
	bool        repack = false, conditional = false;
	const char *strategy = getenv("VRX_UPLOAD_EXPERIMENT");
	if (experiment && strategy) {
		grouped     = !strcmp(strategy, "grouped");
		repack      = !strcmp(strategy, "repack");
		bulk        = !strcmp(strategy, "bulk");
		conditional = !strcmp(strategy, "conditional");
		CHECK(conditional || bulk || grouped || repack || !strcmp(strategy, "shared"));
	}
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
	uint32_t                       *reference = malloc(PIXELS * 4 + 146 * DRAWS);
	CHECK(target && download && reference);
	vrx_sdlgpu_material_t material = {0};
	vrx_frame_t           frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, DRAWS, DRAWS * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	unsigned number = 0;
	for (unsigned i = 0; i < (experiment ? SDL_arraysize(experiments) : SDL_arraysize(scenes)); ++i) {
		const scene_t     *s = (experiment ? experiments : scenes) + i;
		vrx_t2_sdlgpu_t    backend;
		uint32_t           capacity = !experiment && s->kind == BULK ? 64 * MIB : MIB;
		vrx_frame_limits_t limits   = {capacity, MIB, MIB, capacity, WRITES};
		if (experiment) {
			limits.vertex_bytes  = 256 * 1024;
			limits.index_bytes   = 64 * 1024;
			limits.storage_bytes = 512 * 1024;
			if (strategy && !bulk) {
				limits.index_bytes   = 2 * MIB;
				limits.staging_bytes = 2 * MIB;
			}
		}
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
			upload_times = (upload_times_t){0};
			CHECK(vrx_t2_sdlgpu_begin(&backend));
			if (ref && s->kind == FRAGMENTED)
				prime(&backend, device);
			CHECK(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc));
			uint64_t produce = experiment ? SDL_GetTicksNS() : 0;
			if (s->kind <= PHASES || s->kind == MIXED)
				draw_grid(s, &frame, &backend);
			else
				upload(s, &backend.ring, seed);
			if (experiment)
				produce = SDL_GetTicksNS() - produce;
			uint64_t packing = 0;
			uint32_t extra   = 0;
			if ((repack || conditional) && !ref && s->kind != SWEEP) {
				packing   = SDL_GetTicksNS();
				bool pack = conditional ? profitable(backend.ring.uploads, s->kind == MIXED ? 16 * DRAWS : 0) : s->kind == MIXED || s->kind == INTERLEAVED;
				if (pack)
					extra = pack_producers(&backend.ring);
				packing = SDL_GetTicksNS() - packing;
			}
			CHECK(vrx_frame_compile(&frame, &list, ref || s->kind == SWEEP ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
			CHECK(vrx_t2_sdlgpu_submit(&backend, &list));
			const vrx_compile_stats_t *t           = &list.stats;
			bool                       partitioned = experiment && (!strategy || bulk);
			bool                       packed      = repack || (conditional && (s->kind == INTERLEAVED || (s->kind == MIXED && s->size >= 64)));
			CHECK((extra != 0) == (!ref && packed && (s->kind == INTERLEAVED || s->kind == MIXED)));
			if (s->kind == SWEEP) {
				CHECK(t->emitted_copies == s->size && t->transferred_bytes == 65536);
			} else if (s->kind == MIXED) {
				CHECK(t->emitted_draws == DRAWS && t->instances == DRAWS && t->transferred_bytes == 146 * DRAWS);
				unsigned chunks = grouped && s->size > 32 ? 32 : s->size;
				CHECK(t->requested_copies == DRAWS + 3 * chunks);
				CHECK(t->emitted_copies == (ref ? t->requested_copies : packed || partitioned ? 3 :
				                                                                                3 * chunks));
			} else if (s->kind <= PHASES) {
				unsigned draws = ref || s->kind == UNIQUE ? DRAWS : s->kind == PHASES ? 4 :
				                                                                        1;
				CHECK(t->emitted_draws == draws && t->instances == DRAWS && t->transferred_bytes == 146 * DRAWS);
				CHECK(t->emitted_copies == (ref ? DRAWS + 3 : 3));
			} else if (s->kind == BULK) {
				CHECK(!t->emitted_draws && t->emitted_copies == (s->size != 0) && t->transferred_bytes == s->size);
			} else {
				unsigned copies = s->kind == CONTIGUOUS ? 1 : WRITES;
				if (s->kind == INTERLEAVED)
					copies = packed || partitioned ? 2 : grouped ? 64 :
					                                               WRITES;
				CHECK(!t->emitted_draws && t->emitted_copies == (ref ? WRITES : copies));
				CHECK(t->useful_bytes == 5 * WRITES && t->transferred_bytes == 8 * WRITES);
			}
			if (n < -WARMUP || n == SAMPLES - 1)
				verify(s, device, &backend, download, reference, ref, seed);
			printf("frame=%u scene=%s sample=%d input=%u draws=%u instances=%" PRIu64 " requests=%u copies=%u useful_B=%" PRIu64
			       " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu compile_ns=%" PRIu64 " cpu_ns=%" PRIu64
			       " pack_ns=%" PRIu64 " producer_ns=%" PRIu64 " copy_ns=%" PRIu64 " wait_ns=%" PRIu64 " validation_ns=%" PRIu64 " replay_ns=%" PRIu64 " submit_ns=%" PRIu64 "\n",
			++number, s->name, n, t->input_draws, t->emitted_draws, t->instances, t->requested_copies, t->emitted_copies,
			t->useful_bytes, t->transferred_bytes, t->peak_bytes + extra, t->t1_bytes, list.head, t->compile_ns, backend.cpu_frame_ns, packing, produce,
			t->copy_ns, upload_times.wait, upload_times.validate, upload_times.replay, upload_times.submit);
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
