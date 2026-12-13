/* Deterministic CPU workloads. Keep the oracle independent of stream order,
 * compiler batch boundaries and the staging allocator. */
#include "vrx_test_gpu.h"
#include <SDL3/SDL_timer.h>
#include <assert.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LARGE    = 100000,
	UPLOADS     = 8192,
	SAMPLES     = 5,
	MAX_WORKERS = 4 };
typedef enum { EMPTY,
	TINY,
	SORTED,
	IDENTICAL,
	UNIQUE,
	RANDOM,
	ALPHA,
	PAINTER,
	SMALL } workload_t;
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
};

static uint32_t material(workload_t kind, uint32_t id)
{
	if (kind == RANDOM) {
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

typedef struct {
	vrx_buffer_handle_t vertices, indices;
} mesh_buffers_t;

typedef struct {
	const scene_t *scene;
	mesh_buffers_t buffers;
	vrx_buffer_slice_t transforms;
	vrx_stream_t  *stream;
	float (*matrices)[16];
	uint16_t worker;
} job_t;

static void *record(void *arg)
{
	const job_t   *job = arg;
	const scene_t *s   = job->scene;
	for (uint32_t j = job->worker; j < s->n; j += s->workers) {
		uint32_t id         = s->kind == SORTED ? j : s->n - 1 - j;
		uint32_t mesh       = s->kind == UNIQUE ? id : 0;
		bool     ordered    = s->kind == ALPHA || s->kind == PAINTER;
		uint32_t rank       = s->kind == ALPHA ? s->n - 1 - id : id;
		uint64_t key        = VRX_KEY_MAKE(0, ordered ? id % 2 : 0, material(s->kind, id), rank);
		float    matrix[16] = {[0] = 1, [5] = 1, [10] = 1, [12] = (float)id, [15] = 1};
		if (ordered) {
			matrix[12] = 0;
			matrix[14] = (float)id / s->n;
		}
		memcpy(job->matrices[id], matrix, sizeof(matrix));
		vrx_gcmd_indexed_t draw = {
		.geometry = {
			.vertices = {job->buffers.vertices, mesh * 60, 60},
			.indices = {job->buffers.indices, mesh * 6, 6},
			.vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3,
		},
		.instance_count = 1,
		.transforms = {job->transforms.buffer, job->transforms.byte_offset + id * VRX_TRANSFORM_BYTES, VRX_TRANSFORM_BYTES},
		.flags              = ordered ? 0 : VRX_GCMD_INDEXED_BATCHABLE,
		};
		assert(vrx_stream_submit_indexed(job->stream, job->worker, key, &draw));
	}
	return NULL;
}

static void produce(const scene_t *s, vrx_stream_t *stream, vrx_transforms_t *transforms, mesh_buffers_t buffers)
{
	vrx_gring_slice_t slice;
	if (s->kind == SMALL) {
		for (uint32_t i = 0; i < UPLOADS; ++i) {
			assert(vrx_gring_alloc(transforms->ring, 5, 8, &slice));
			memset(slice.cpu_ptr, i, 5);
		}
	}
	if (!s->n)
		return;
	assert(vrx_transforms_alloc(transforms, s->n, &slice));
	pthread_t threads[MAX_WORKERS];
	job_t     jobs[MAX_WORKERS];
	for (uint16_t w = 0; w < s->workers; ++w) {
		jobs[w] = (job_t){s, buffers, vrx_gring_buffer(slice, VRX_DYNAMIC_STORAGE_BUFFER), stream, slice.cpu_ptr, w};
		if (s->workers == 1)
			record(&jobs[w]);
		else
			assert(!pthread_create(&threads[w], NULL, record, &jobs[w]));
	}
	if (s->workers > 1)
		for (uint16_t w = 0; w < s->workers; ++w)
			assert(!pthread_join(threads[w], NULL));
}

/* Execute each logical copy separately, including one instance record per
 * original draw. Gaps are zero because the fixture starts with zeroed storage. */
static void reference_bytes(const scene_t *s, const uint32_t *order, uint8_t *bytes)
{
	if (s->kind == SMALL) {
		for (uint32_t i = 0; i < UPLOADS; ++i)
			memset(bytes + 8 * i, i, 5);
	}
	for (uint32_t i = 0; i < s->n; ++i) {
		float                   model[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, (float)i, 0, 0, 1};
		vrx_t2_instance_index_t instance  = {.index = order[i]};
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
const uint8_t *expected, uint8_t *storage, bool reference, mesh_buffers_t mesh_buffers)
{
	uint32_t size     = s->kind == SMALL ? UPLOADS * 8 : s->n * 80;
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
			assert(upload.handle == copies++ && upload.size == size);
			assert(!upload.source_offset && !upload.destination_offset);
			memcpy(storage + upload.destination_offset, list->ring->mapped_base + upload.source_offset, upload.size);
			assert(!memcmp(storage, expected, size));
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
			assert(draw.count == 3 && draw.instance_count && copies == 3);
			assert(!reference || draw.instance_count == 1);
			++draws;
			batches += draw.instance_count > 1;
			for (uint32_t i = 0; i < draw.instance_count; ++i) {
				assert(seen < s->n && base == s->n * 4 + seen);
				uint32_t id   = order[seen++];
				uint32_t mesh = s->kind == UNIQUE ? id : 0;
				assert(vertex == mesh * 60 && index == mesh * 6);
				assert(mat == material(s->kind, id));
				assert(pipeline == ((s->kind == ALPHA || s->kind == PAINTER) ? id % 2 : 0));
				vrx_t2_instance_index_t instance;
				memcpy(&instance, storage + base++ * sizeof(instance), sizeof(instance));
				assert(instance.index == id);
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
	assert(seen == s->n && copies == (size ? 3u : 0u));
	const vrx_compile_stats_t *t = &list->stats;
	assert(t->input_draws == seen && t->emitted_draws == draws && t->instances == seen);
	assert(t->batches == batches && t->emitted_copies == copies && t->transferred_bytes == size * copies);
	assert(t->pipeline_changes == pipes && t->material_changes == materials && t->buffer_changes == buffers);
	assert(t->requested_copies == (s->kind == SMALL ? UPLOADS : draws + (s->n != 0)));
	assert(t->useful_bytes == (s->kind == SMALL ? UPLOADS * 5 : size));
	assert(t->peak_bytes >= list->head + list->staging_size && t->batch_ns <= t->compile_ns);
	uint32_t expected_draws = s->n;
	if (!reference && (s->kind == SORTED || s->kind == IDENTICAL))
		expected_draws = 1;
	if (!reference && s->kind == RANDOM)
		expected_draws = 256;
	assert(draws == expected_draws);
}

typedef struct {
	uint64_t            cpu_ns;
	vrx_compile_stats_t stats;
} sample_t;

static int by_cpu_time(const void *a, const void *b)
{
	uint64_t x = ((const sample_t *)a)->cpu_ns, y = ((const sample_t *)b)->cpu_ns;
	return (x > y) - (x < y);
}

static void run(const scene_t *s, vrx_compile_mode_t mode)
{
	uint32_t capacity = s->kind == SMALL ? UPLOADS * 8 : (s->n * 80 + 255) & ~255u;
	if (!capacity)
		capacity = 256;
	uint32_t *order   = calloc(s->n + 1, sizeof(*order));
	uint8_t  *expected = calloc(1, capacity), *storage = malloc(capacity);
	assert(order && expected && storage);
	for (uint32_t i = 0; i < s->n; ++i)
		order[i] = s->kind == ALPHA ? s->n - 1 - i : i;
	if (s->kind == RANDOM)
		qsort(order, s->n, sizeof(*order), by_material);
	reference_bytes(s, order, expected);
	vrx_stream_t          stream;
	vrx_t2_sdlgpu_t backend;
	vrx_t2cmd_list_t      list;
	vrx_t2cmd_list_init(&list);
	uint32_t per_worker = s->n ? s->n / s->workers : 1;
	assert(vrx_stream_init(&stream, s->workers, per_worker, per_worker * sizeof(vrx_gcmd_indexed_t)));
	test_backend_init(&backend, capacity);
	mesh_buffers_t buffers = {
		test_buffer(&backend, VRX_BUFFER_VERTEX, LARGE * 60),
		test_buffer(&backend, VRX_BUFFER_INDEX, LARGE * 6),
	};
	sample_t samples[SAMPLES];
	bool     reference = mode == VRX_COMPILE_REFERENCE;
	for (int trial = -1; trial < SAMPLES; ++trial) {
		uint64_t start = SDL_GetTicksNS();
		test_begin(&backend, &stream);
		produce(s, &stream, &backend.transforms, buffers);
		if (s->kind == ALPHA || s->kind == PAINTER)
			vrx_stream_sort_ranked(&stream);
		else if (reference)
			vrx_stream_qsort(&stream);
		else
			vrx_stream_rsort(&stream);
		assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, mode));
		uint64_t cpu = SDL_GetTicksNS() - start;
		verify(s, &list, order, expected, storage, reference, buffers);
		assert(vrx_t2_sdlgpu_cancel(&backend));
		if (trial >= 0)
			samples[trial] = (sample_t){cpu, list.stats};
	}
	qsort(samples, SAMPLES, sizeof(*samples), by_cpu_time);
	const sample_t            *median = &samples[SAMPLES / 2];
	const vrx_compile_stats_t *t      = &median->stats;
	printf("%s,%u,%s,ok,%u,%u,%u,%" PRIu64 ",%u,%u,%" PRIu64 ",%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%zu,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",NA\n",
	s->name, s->workers, reference ? "reference" : "optimized", t->input_draws, t->emitted_draws, t->batches, t->instances,
	t->pipeline_changes, t->material_changes, t->buffer_changes, t->requested_copies, t->emitted_copies,
	t->useful_bytes, t->transferred_bytes, t->peak_bytes, list.head, t->sort_ns, t->batch_ns, t->compile_ns, median->cpu_ns);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
	vrx_stream_fini(&stream);
	free(storage);
	free(expected);
	free(order);
}

int main(void)
{
	puts("scene,workers,mode,result,input,draws,batches,instances,pipelines,materials,buffers,requests,copies,useful_B,transfer_B,peak_B,t2_B,sort_ns,batch_ns,compile_ns,cpu_ns,gpu_ns");
	for (size_t i = 0; i < sizeof(scenes) / sizeof(*scenes); ++i) {
		run(&scenes[i], VRX_COMPILE_REFERENCE);
		run(&scenes[i], VRX_COMPILE_OPTIMIZED);
	}
	return 0;
}
