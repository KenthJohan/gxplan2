#pragma once
/* Deterministic CPU workloads. Keep the oracle independent of frame order,
 * compiler batch boundaries and the staging allocator. */
#include <pool.h>
#include "test_gpu.h"
#include "../../src/rendering/vrx_t2.h"
#include <SDL3/SDL_timer.h>
#include <assert.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LARGE    = 100000,
	UPLOADS     = 8192,
	MIB         = 1024 * 1024,
	MAX_WORKERS = POOL_LIMIT };
typedef enum { EMPTY,
	TINY,
	DIRECT,
	SORTED,
	IDENTICAL,
	UNIQUE,
	RANDOM,
	ALPHA,
	PAINTER,
	PHASES,
	SMALL,
	FRAGMENTED,
	INTERLEAVED,
	MIXED } workload_t;
typedef struct {
	const char *name;
	workload_t  kind;
	uint32_t    n, workers;
} scene_t;

static const scene_t scenes[] = {
{"empty", EMPTY, 0, 1},
{"tiny", TINY, 1, 1},
{"sorted", SORTED, LARGE, 1},
{"identical", IDENTICAL, LARGE, 1},
{"identical", IDENTICAL, LARGE, 2},
{"identical", IDENTICAL, LARGE, 4},
{"unique", UNIQUE, LARGE, 1},
{"materials", RANDOM, LARGE, 1},
{"transparent", ALPHA, 64, 4},
{"painter", PAINTER, 64, 4},
{"uploads", SMALL, 0, 1},
{"mixed_16MiB", MIXED, 0, 1},
{"fragmented", FRAGMENTED, 0, 1},
{"interleaved", INTERLEAVED, 0, 1},
{"pair_direct", DIRECT, 2, 1},
{"pair", IDENTICAL, 2, 1},
};

static bool small_writes(workload_t kind)
{
	return kind == SMALL || kind == FRAGMENTED || kind == INTERLEAVED;
}

static uint32_t pipeline_id(workload_t kind, uint32_t id)
{
	if (kind == PHASES)
		return id % 4;
	return kind == ALPHA || kind == PAINTER ? id % 2 : 0;
}

static uint32_t material(workload_t kind, uint32_t id)
{
	if (kind == RANDOM || kind == PHASES) {
		uint32_t x = id + 0x12345678u;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		return (x >> 8) & 255;
	}
	return kind == ALPHA || kind == PAINTER ? 3 - id % 4 : 0;
}

static int by_material(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	int      diff = (int)material(RANDOM, x) - (int)material(RANDOM, y);
	return diff ? diff : (x > y) - (x < y);
}

static int by_phase(const void *a, const void *b)
{
	int diff = (int)(*(const uint32_t *)a % 4) - (int)(*(const uint32_t *)b % 4);
	return diff ? diff : by_material(a, b);
}

typedef struct {
	vrx_buffer_handle_t vertices, indices;
} mesh_buffers_t;

typedef struct {
	const scene_t    *scene;
	mesh_buffers_t    buffers;
	vrx_gring_slice_t instances;
	vrx_encoder_t     encoder;
	float (*matrices)[16];
	uint16_t worker;
	uint64_t elapsed;
} job_t;

static void *record(void *arg)
{
	job_t         *job   = arg;
	uint64_t       start = SDL_GetTicksNS();
	const scene_t *s     = job->scene;
	for (uint32_t j = job->worker; j < s->n; j += s->workers) {
		uint32_t   id         = s->kind == SORTED ? j : s->n - 1 - j;
		uint32_t   mesh       = s->kind == UNIQUE ? id : 0;
		bool       ordered    = s->kind == ALPHA || s->kind == PAINTER;
		vrx_draw_t meta       = {.phase = s->kind == PHASES ? id % 4 : 0, .pipeline = pipeline_id(s->kind, id), .material = material(s->kind, id), .depth = ordered ? id : 0, .sequence = id};
		float      matrix[16] = {[0] = 1, [5] = 1, [10] = 1, [12] = (float)id, [15] = 1};
		if (ordered) {
			matrix[12] = 0;
			matrix[14] = (float)id / s->n;
		}
		memcpy(job->matrices[id], matrix, sizeof(matrix));
		vrx_gcmd_indexed_t draw = {
		.geometry = {
		.vertices      = {job->buffers.vertices, mesh * 60, 60},
		.indices       = {job->buffers.indices, mesh * 6, 6},
		.vertex_stride = 20,
		.index_format  = VRX_INDEX_U16,
		.count         = 3,
		},
		.instance_count = 1,
		.instance_owner = job->instances.instance_owner,
		.instances      = {job->instances.destination.buffer, job->instances.destination.byte_offset + id * sizeof(float[16]), sizeof(float[16])},
		.flags          = (ordered || s->kind == DIRECT) ? 0 : VRX_GCMD_INDEXED_BATCHABLE,
		};
		assert(vrx_encoder_indexed(job->encoder, meta, &draw));
	}
	job->elapsed = SDL_GetTicksNS() - start;
	return NULL;
}

typedef struct {
	vrx_buffer_handle_t vertices, indices, storage;
} targets_t;

typedef struct {
	test_pool_t pool;
	job_t       jobs[MAX_WORKERS];
	uint64_t    record, sync;
} pool_t;

static bool record_worker(void *arg, uint32_t worker)
{
	job_t *jobs = arg;
	record(jobs + worker);
	return true;
}

static targets_t produce(const scene_t *s, vrx_frame_t *frame, vrx_gring_allocator_t *ring, mesh_buffers_t buffers, pool_t *p, bool persistent)
{
	uint64_t          start = SDL_GetTicksNS();
	vrx_gring_slice_t slice;
	targets_t         targets = {0};
	if (s->kind == MIXED) {
		assert(vrx_gring_alloc(ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 8 * MIB, 4}}, &slice));
		memset(slice.cpu_ptr, 1, 8 * MIB);
		targets.vertices = slice.destination.buffer;
		assert(vrx_gring_alloc(ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 2 * MIB, 2}}, &slice));
		memset(slice.cpu_ptr, 2, 2 * MIB);
		targets.indices = slice.destination.buffer;
		assert(vrx_gring_alloc(ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 6 * MIB, 16}}, &slice));
		memset(slice.cpu_ptr, 3, 6 * MIB);
		targets.storage = slice.destination.buffer;
	}
	if (small_writes(s->kind)) {
		for (uint32_t i = 0; i < UPLOADS; ++i) {
			bool vertex = s->kind == INTERLEAVED && (i & 1);
			assert(vrx_gring_alloc(ring, &(vrx_allocation_t){vertex ? VRX_ALLOC_VERTEX : VRX_ALLOC_STORAGE, 1, {0, 5, s->kind == FRAGMENTED ? 16 : 8}}, &slice));
			memset(slice.cpu_ptr, i, 5);
			if (vertex)
				targets.vertices = slice.destination.buffer;
			else
				targets.storage = slice.destination.buffer;
		}
	}
	if (!s->n) {
		p->record = SDL_GetTicksNS() - start;
		return targets;
	}
	assert(vrx_gring_alloc(ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, s->n, {1, 64, 64}}, &slice));
	for (uint16_t w = 0; w < s->workers; ++w)
		p->jobs[w] = (job_t){.scene = s, .buffers = buffers, .instances = slice, .encoder = vrx_frame_encoder(frame, w), .matrices = slice.cpu_ptr, .worker = w};
	uint64_t launched = SDL_GetTicksNS();
	if (persistent) {
		assert(dispatch(&p->pool, s->workers, record_worker, p->jobs));
	} else if (s->workers == 1) {
		record(&p->jobs[0]);
	} else {
		for (uint16_t w = 0; w < s->workers; ++w)
			assert(!pthread_create(&p->pool.threads[w], NULL, record, &p->jobs[w]));
		for (uint16_t w = 0; w < s->workers; ++w)
			assert(!pthread_join(p->pool.threads[w], NULL));
	}
	uint64_t duration = SDL_GetTicksNS() - launched;
	p->record         = 0;
	for (uint16_t w = 0; w < s->workers; ++w)
		if (p->jobs[w].elapsed > p->record)
			p->record = p->jobs[w].elapsed;
	p->sync         = duration - p->record;
	targets.storage = slice.destination.buffer;
	return targets;
}

/* Execute each logical copy separately, including one instance record per
 * original draw. Expect zeroed tails even on a reused mapping. */
static void reference_bytes(const scene_t *s, const uint32_t *order, uint8_t *bytes)
{
	if (s->kind == MIXED) {
		memset(bytes, 1, 8 * MIB);
		memset(bytes + 8 * MIB, 2, 2 * MIB);
		memset(bytes + 10 * MIB, 3, 6 * MIB);
	}
	if (small_writes(s->kind)) {
		/* Reference executes each logical write into a separate destination image.
		 * Untouched gaps retain their sentinel, including the final eight bytes. */
		if (s->kind == FRAGMENTED)
			memset(bytes, 0xcd, 16 * UPLOADS);
		for (uint32_t i = 0; i < UPLOADS; ++i) {
			uint32_t dst = s->kind == FRAGMENTED ? 16 * i : s->kind == INTERLEAVED ? 8 * (i / 2 + (i % 2) * (UPLOADS / 2)) :
			                                                                         8 * i;
			memset(bytes + dst, i, 5);
			memset(bytes + dst + 5, 0, 3);
		}
	}
	for (uint32_t i = 0; i < s->n; ++i) {
		float                 model[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, (float)i, 0, 0, 1};
		vrx_instance_record_t instance  = {.byte_offset = order[i] * 64};
		if (s->kind == ALPHA || s->kind == PAINTER) {
			model[12] = 0;
			model[14] = (float)i / s->n;
		}
		memcpy(bytes + i * sizeof(model), model, sizeof(model));
		memcpy(bytes + s->n * sizeof(model) + i * sizeof(instance), &instance, sizeof(instance));
	}
}

/* Replay uploads and expand instanced draws into shader-visible inputs.
 * Check each mode against the same independently generated oracle. */
static void verify(const scene_t *s, const vrx_t2cmd_list_t *list, const uint32_t *order,
const uint8_t *expected, uint8_t *storage, bool reference, mesh_buffers_t mesh_buffers, targets_t targets)
{
	uint32_t size        = s->kind == MIXED ? 16 * MIB : small_writes(s->kind) ? UPLOADS * 8 :
	                                                                             s->n * 80;
	uint32_t transferred = 0;
	uint32_t image_size  = s->kind == FRAGMENTED ? 16 * UPLOADS : size;
	memset(storage, 0xcd, image_size);
	uint32_t pipeline = UINT32_MAX, mat = UINT32_MAX, vertex = UINT32_MAX, index = UINT32_MAX;
	uint32_t base = UINT32_MAX, seen = 0, draws = 0, copies = 0, batches = 0;
	uint32_t pipes = 0, materials = 0, buffers = 0;
	for (size_t cursor = 0; cursor < list->head;) {
		const uint8_t *data = list->buffer + cursor;
		uint32_t       op;
		assert(list->head - cursor >= sizeof(op));
		memcpy(&op, data, sizeof(op));
		size_t width = vrx_t2_op_size(op);
		assert(width && width <= list->head - cursor);
		cursor += width;
		switch (op) {
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t upload;
			memcpy(&upload, data, sizeof(upload));
			vrx_buffer_slice_t dst = upload.destination;
			assert(upload.source_generation == list->generation && upload.source_offset == (s->kind == FRAGMENTED ? 16 * copies : transferred));
			uint32_t offset = dst.byte_offset;
			if (s->kind == MIXED) {
				const uint32_t sizes[]   = {8 * MIB, 2 * MIB, 6 * MIB};
				const uint32_t starts[]  = {0, 8 * MIB, 10 * MIB};
				const uint64_t handles[] = {targets.vertices.id, targets.indices.id, targets.storage.id};
				assert(copies < 3 && !offset && dst.byte_size == sizes[copies]);
				assert(dst.buffer.id == handles[copies]);
				offset = starts[copies];
			} else if (s->kind == FRAGMENTED) {
				assert(dst.buffer.id == targets.storage.id && offset == copies * 16 && dst.byte_size == 8);
			} else if (s->kind == INTERLEAVED) {
				assert(dst.buffer.id == (copies % 2 ? targets.vertices.id : targets.storage.id));
				assert(dst.byte_size == 8 && offset == 8 * (copies / 2));
				if (copies % 2)
					offset += 4 * UPLOADS;
			} else {
				assert(dst.buffer.id == targets.storage.id && offset == transferred);
				if (reference)
					assert(dst.byte_size == (s->kind == SMALL ? 8u : copies ? 16u :
					                                                          s->n * 64));
			}
			assert(dst.byte_size && dst.byte_size <= size - transferred);
			assert(offset <= image_size && dst.byte_size <= image_size - offset);
			assert(upload.source_offset <= list->staging_size && dst.byte_size <= list->staging_size - upload.source_offset);
			memcpy(storage + offset, list->ring->mapped_base + upload.source_offset, dst.byte_size);
			transferred += dst.byte_size;
			++copies;
			break;
		}
		case VRX_T2OP_BIND_PIPELINE:
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t bind;
			memcpy(&bind, data, sizeof(bind));
			if (op == VRX_T2OP_BIND_PIPELINE) {
				pipeline = bind.handle;
				++pipes;
			} else {
				mat = bind.handle;
				++materials;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER: {
			vrx_t2cmd_bind_buffer_t bind;
			memcpy(&bind, data, sizeof(bind));
			if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
				assert(bind.slice.buffer.id == mesh_buffers.vertices.id && bind.slice.byte_size == 60 && bind.element_size == 20);
				vertex = bind.slice.byte_offset;
			} else {
				assert(bind.slice.buffer.id == mesh_buffers.indices.id && bind.slice.byte_size == 6 && bind.element_size == VRX_INDEX_U16);
				index = bind.slice.byte_offset;
			}
			++buffers;
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER:
			++buffers;
			break;
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
			vrx_t2cmd_instance_index_offset_t push;
			memcpy(&push, data, sizeof(push));
			base = push.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED: {
			vrx_t2cmd_draw_t draw;
			memcpy(&draw, data, sizeof(draw));
			assert(draw.count == 3 && draw.instance_count && transferred == size);
			assert(!reference || draw.instance_count == 1);
			++draws;
			batches += draw.instance_count > 1;
			for (uint32_t i = 0; i < draw.instance_count; ++i) {
				assert(seen < s->n && base == s->n * 4 + seen);
				uint32_t id   = order[seen++];
				uint32_t mesh = s->kind == UNIQUE ? id : 0;
				assert(vertex == mesh * 60 && index == mesh * 6);
				assert(mat == material(s->kind, id));
				assert(pipeline == pipeline_id(s->kind, id));
				vrx_instance_record_t instance;
				memcpy(&instance, storage + base++ * sizeof(instance), sizeof(instance));
				assert(instance.byte_offset == id * 64);
			}
			break;
		}
		case VRX_T2OP_BEGIN_COPY_PASS:
		case VRX_T2OP_END_COPY_PASS:
		case VRX_T2OP_BEGIN_RENDER_PASS:
		case VRX_T2OP_END_RENDER_PASS:
			break;
		default:
			assert(0);
		}
	}
	assert(seen == s->n && transferred == size && !memcmp(storage, expected, image_size));
	uint32_t requests = s->kind == MIXED ? 3u : small_writes(s->kind) ? UPLOADS :
	                                                                    draws + (s->n != 0);
	assert(copies == (reference || s->kind == MIXED || s->kind == FRAGMENTED || s->kind == INTERLEAVED ? requests : (size != 0)));
	const vrx_compile_stats_t *t = &list->stats;
	assert(t->input_draws == seen && t->emitted_draws == draws && t->instances == seen);
	assert(t->batches == batches && t->emitted_copies == copies && t->transferred_bytes == transferred);
	assert(t->pipeline_changes == pipes && t->material_changes == materials && t->buffer_changes == buffers);
	assert(t->requested_copies == requests);
	assert(t->useful_bytes == (small_writes(s->kind) ? UPLOADS * 5 : size));
	assert(t->peak_bytes >= list->head + list->staging_size && t->batch_ns <= t->compile_ns);
	uint32_t expected_draws = s->n;
	if (!reference && (s->kind == SORTED || s->kind == IDENTICAL))
		expected_draws = 1;
	if (!reference && s->kind == RANDOM)
		expected_draws = 256;
	if (!reference && s->kind == PHASES)
		expected_draws = 1024;
	assert(draws == expected_draws);
}

typedef struct {
	uint32_t        *order;
	uint8_t         *expected, *storage;
	vrx_frame_t      frame;
	vrx_backend_t    backend;
	vrx_t2cmd_list_t list;
	mesh_buffers_t   buffers;
	vrx_phase_desc_t phases[4];
	vrx_pass_desc_t  pass;
	vrx_frame_desc_t desc;
} replay_t;

static void replay_init(replay_t *ctx, const scene_t *s)
{
	uint32_t capacity = s->kind == MIXED ? 16 * MIB : s->kind == FRAGMENTED ? 16 * UPLOADS :
	                                                  small_writes(s->kind) ? UPLOADS * 8 :
	                                                                          (s->n * 80 + 255) & ~255u;
	if (!capacity)
		capacity = 256;
	ctx->order    = calloc(s->n + 1, sizeof(*ctx->order));
	ctx->expected = calloc(1, capacity);
	ctx->storage  = malloc(capacity);
	assert(ctx->order && ctx->expected && ctx->storage);
	for (uint32_t i = 0; i < s->n; ++i)
		ctx->order[i] = s->kind == ALPHA ? s->n - 1 - i : i;
	if (s->kind == RANDOM)
		qsort(ctx->order, s->n, sizeof(*ctx->order), by_material);
	if (s->kind == PHASES)
		qsort(ctx->order, s->n, sizeof(*ctx->order), by_phase);
	reference_bytes(s, ctx->order, ctx->expected);
	vrx_t2cmd_list_init(&ctx->list);
	uint32_t per_worker = s->n ? s->n / s->workers : 1;
	assert(vrx_frame_init(&ctx->frame, &(vrx_encoder_desc_t){s->workers, per_worker, per_worker * sizeof(vrx_gcmd_indexed_t)}));
	vrx_frame_limits_t limits = {capacity, 256, 256, capacity, small_writes(s->kind) ? UPLOADS : s->n + 1};
	if (s->kind == INTERLEAVED)
		limits.vertex_bytes = 4 * UPLOADS;
	if (s->kind == MIXED)
		limits = (vrx_frame_limits_t){16 * MIB, 8 * MIB, 2 * MIB, 6 * MIB, 3};
	test_backend_init_limits(&ctx->backend, &limits);
	ctx->buffers = (mesh_buffers_t){
	test_buffer(&ctx->backend, VRX_BUFFER_VERTEX, LARGE * 60),
	test_buffer(&ctx->backend, VRX_BUFFER_INDEX, LARGE * 6),
	};

	for (unsigned i = 0; i < 4; ++i)
		ctx->phases[i].order = s->kind == ALPHA ? VRX_PHASE_BACK_TO_FRONT : s->kind == PAINTER ? VRX_PHASE_STRICT :
		                                                                                         VRX_PHASE_OPAQUE;
	ctx->pass = (vrx_pass_desc_t){.phases = ctx->phases, .phase_count = s->kind == PHASES ? 4 : 1};
	ctx->desc = (vrx_frame_desc_t){&ctx->pass, 1};
}

static void replay_fini(replay_t *ctx)
{
	vrx_t2cmd_list_free(&ctx->list);
	assert(vrx_backend_fini(&ctx->backend));
	vrx_frame_fini(&ctx->frame);
	free(ctx->storage);
	free(ctx->expected);
	free(ctx->order);
}
