#include "vrx_test_gpu.h"
#include "../vendor/vrx/src/vrx_t2.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static vrx_gcmd_array_t array_draw(vrx_t2_sdlgpu_t *backend)
{
	return (vrx_gcmd_array_t){
	.geometry       = {.vertices = {test_buffer(backend, VRX_BUFFER_VERTEX, 64), 0, 64}, .vertex_stride = 4, .count = 3},
	.instance_count = 1,
	};
}

static vrx_gcmd_indexed_t indexed_draw(vrx_t2_sdlgpu_t *backend, vrx_gring_slice_t matrices)
{
	return (vrx_gcmd_indexed_t){
	.geometry = {
	.vertices      = {test_buffer(backend, VRX_BUFFER_VERTEX, 64), 0, 64},
	.indices       = {test_buffer(backend, VRX_BUFFER_INDEX, 64), 0, 64},
	.vertex_stride = 4,
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.transforms     = matrices.destination,
	.instance_count = 1,
	};
}

enum { WORKERS = 4,
	ALLOCS     = 128 };

typedef struct {
	vrx_gring_allocator_t *ring;
	uint32_t               offsets[ALLOCS];
	unsigned char          value;
} worker_t;

static void *allocate_worker(void *arg)
{
	worker_t *worker = arg;
	for (int i = 0; i < ALLOCS; ++i) {
		vrx_gring_slice_t slice;
		assert(vrx_gring_alloc(worker->ring, VRX_BUFFER_STORAGE, 16, 16, &slice));
		worker->offsets[i] = slice.destination.byte_offset;
		memset(slice.cpu_ptr, worker->value, 16);
	}
	return NULL;
}

static void test_ring_threads(void)
{
	vrx_gring_allocator_t ring;
	unsigned char        *mapped = aligned_alloc(256, WORKERS * ALLOCS * 16);
	vrx_frame_limits_t    limits = test_limits(WORKERS * ALLOCS * 16);
	assert(mapped && vrx_gring_allocator_init(&ring, &limits));
	assert(vrx_gring_begin(&ring, 0, mapped));
	pthread_t threads[WORKERS];
	worker_t  workers[WORKERS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		workers[i].ring  = &ring;
		workers[i].value = (unsigned char)(i + 1);
		assert(pthread_create(&threads[i], NULL, allocate_worker, &workers[i]) == 0);
	}
	for (int i = 0; i < WORKERS; ++i)
		assert(pthread_join(threads[i], NULL) == 0);
	uint32_t requests;
	uint64_t useful;
	vrx_gring_get_usage(&ring, &requests, &useful);
	assert(requests == WORKERS * ALLOCS);
	assert(useful == WORKERS * ALLOCS * 16);
	bool used[WORKERS * ALLOCS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		for (int j = 0; j < ALLOCS; ++j) {
			uint32_t offset = workers[i].offsets[j];
			assert(offset % 16 == 0 && offset / 16 < WORKERS * ALLOCS && !used[offset / 16]);
			used[offset / 16] = true;
			for (int k = 0; k < 16; ++k)
				assert(mapped[offset + k] == workers[i].value);
		}
	}
	vrx_gring_allocator_fini(&ring);
	free(mapped);
}

_Static_assert(_Generic(((vrx_t2cmd_list_t *)0)->buffer, const uint8_t *: 1, default: 0), "T2 must be read-only to consumers");

static void test_recording(void)
{
	vrx_frame_t      frame;
	vrx_t2_sdlgpu_t  backend;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(!vrx_frame_init(&frame, &(vrx_encoder_desc_t){0, 1, 1}));
	assert(!vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, UINT32_MAX, 128}));
	assert(!vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 1, SIZE_MAX}));
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 2, 2 * sizeof(vrx_gcmd_indexed_t)}));
	vrx_gcmd_array_t draw = array_draw(&backend);
	vrx_draw_t       meta = {.pipeline = UINT16_MAX, .material = UINT16_MAX, .sequence = UINT32_MAX};
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(!vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &draw));
	test_begin(&backend, &frame);
	vrx_encoder_t worker = vrx_frame_encoder(&frame, 0);
	assert(!vrx_encoder_array(vrx_frame_encoder(&frame, 2), meta, &draw));
	assert(!vrx_encoder_array(worker, meta, NULL));
	assert(!vrx_encoder_indexed(worker, meta, NULL));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.pass = 256}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.pass = 1}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.phase = 1}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.pipeline = 65536}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.material = 65536}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.flags = 4}, &draw));
	assert(vrx_encoder_array(worker, meta, &draw));
	assert(!vrx_encoder_array(worker, meta, &draw)); /* payload limit */
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, 1, &matrices));
	vrx_gcmd_indexed_t indexed = indexed_draw(&backend, matrices);
	vrx_encoder_t      other   = vrx_frame_encoder(&frame, 1);
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_indexed(other, (vrx_draw_t){.sequence = i}, &indexed));
	assert(!vrx_encoder_indexed(other, meta, &indexed));
	draw.geometry.count    = 0;
	indexed.instance_count = 0;
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(list.stats.input_draws == 3);
	assert(list.stats.t1_bytes == 3 * 16 + sizeof(draw) + 2 * 64);
	assert(!vrx_encoder_array(worker, meta, &draw));
	assert(!vrx_frame_begin(&frame, backend.resources, &backend.transforms, &test_desc));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped); /* compact but unbound */
	assert(vrx_t2_sdlgpu_cancel(&backend));
	test_begin(&backend, &frame);
	draw.geometry.count = 3;
	assert(!vrx_encoder_array(worker, meta, &draw)); /* stale encoder */
	worker = vrx_frame_encoder(&frame, 0);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(!list.stats.input_draws && !list.stats.t1_bytes);
	assert(!vrx_encoder_array(worker, meta, &draw)); /* unused capacity after sealing */
	assert(vrx_t2_sdlgpu_cancel(&backend));
	test_begin(&backend, &frame);
	worker = vrx_frame_encoder(&frame, 0);
	assert(vrx_encoder_array(worker, meta, &draw));
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 1), meta, &draw));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE) && !list.head);
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED) && !list.stats.input_draws);
	assert(!vrx_transforms_alloc(&backend.transforms, 1, &matrices));
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static void test_ring(void)
{
	vrx_gring_allocator_t ring;
	vrx_gring_slice_t     a, b;
	void                 *mapped = aligned_alloc(256, 512);
	assert(mapped);
	vrx_frame_limits_t limits = test_limits(512);
	limits.index_bytes        = 255;
	assert(!vrx_gring_allocator_init(&ring, &limits));
	limits.index_bytes   = 256;
	limits.storage_bytes = UINT32_MAX & ~255u;
	assert(!vrx_gring_allocator_init(&ring, &limits));
	limits.storage_bytes = 768;
	assert(vrx_gring_allocator_init(&ring, &limits));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 1, 1, &a));
	assert(!vrx_gring_begin(&ring, VRX_FRAMES_IN_FLIGHT, mapped));
	assert(vrx_gring_begin(&ring, 2, (char *)mapped + 4));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 4, 8, &a));
	assert(vrx_gring_begin(&ring, 2, mapped));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 0, 4, &a));
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 3, 4, &a));
	assert(a.destination.byte_offset == 1024 && a.cpu_ptr == mapped);
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_INDEX, 6, 16, &b));
	assert(b.destination.byte_offset == 512 && b.cpu_ptr == (char *)mapped + 16);
	assert(a.destination.buffer.id != b.destination.buffer.id);
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_STORAGE, 64, 64, &a));
	assert(a.destination.byte_offset == 1536 && a.cpu_ptr == (char *)mapped + 64);
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 1, 0, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 1, 3, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 1, 512, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_COPY_SRC, 1, 4, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX, 1, 4, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_STORAGE, UINT32_MAX, 16, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_INDEX, 249, 4, &a));
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 385, 4, &a));
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_INDEX, 248, 4, &a));
	assert(a.destination.byte_offset == 520 && a.cpu_ptr == (char *)mapped + 128);
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 136, 4, &a));
	assert(a.destination.byte_offset == 1028 && a.cpu_ptr == (char *)mapped + 376);
	assert(!vrx_gring_alloc(&ring, VRX_BUFFER_STORAGE, 1, 1, &a));
	vrx_gring_allocator_fini(&ring);
	free(mapped);
}

typedef struct {
	vrx_transforms_t *transforms;
	uint32_t          indices[ALLOCS];
} transform_worker_t;

static void *allocate_transform_worker(void *arg)
{
	transform_worker_t *worker = arg;
	for (int i = 0; i < ALLOCS; ++i) {
		vrx_gring_slice_t slice;
		assert(vrx_transforms_alloc(worker->transforms, 1, &slice));
		worker->indices[i] = slice.destination.byte_offset / VRX_TRANSFORM_BYTES;
		memset(slice.cpu_ptr, i, VRX_TRANSFORM_BYTES);
	}
	return NULL;
}

static void test_transforms(void)
{
	enum { CAPACITY = WORKERS * ALLOCS * VRX_TRANSFORM_BYTES };
	void                 *mapped = aligned_alloc(256, CAPACITY);
	vrx_gring_allocator_t ring;
	vrx_transforms_t      transforms = {0};
	vrx_frame_limits_t    limits     = test_limits(CAPACITY);
	assert(mapped && vrx_gring_allocator_init(&ring, &limits));
	assert(vrx_transforms_init(&transforms, &ring));
	assert(!vrx_transforms_alloc(&transforms, 1, NULL));
	assert(vrx_transforms_begin(&transforms, 2, mapped));
	vrx_gring_slice_t geometry, generic, matrices;
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_VERTEX, 1, 1, &geometry));
	assert(vrx_gring_alloc(&ring, VRX_BUFFER_STORAGE, 64, 64, &generic));
	assert(vrx_transforms_alloc(&transforms, 2, &matrices));
	uint32_t base = matrices.destination.byte_offset / VRX_TRANSFORM_BYTES;
	assert(!vrx_transforms_valid(&transforms, base - 2, 1));
	assert(!vrx_transforms_valid(&transforms, base - 1, 1));
	assert(!vrx_transforms_valid(&transforms, base - 1, 2));
	assert(vrx_transforms_valid(&transforms, base, 2));
	assert(vrx_transforms_valid(&transforms, base + 1, 1));
	assert(!vrx_transforms_valid(&transforms, base, 3));
	assert(!vrx_transforms_valid(&transforms, UINT32_MAX, UINT32_MAX));
	assert(!vrx_transforms_alloc(&transforms, 0, &matrices));
	assert(!vrx_transforms_alloc(&transforms, UINT32_MAX, &matrices));
	assert(!vrx_transforms_alloc(&transforms, 1, NULL));
	assert(vrx_transforms_begin(&transforms, 0, mapped));
	assert(!vrx_transforms_valid(&transforms, base, 1));
	assert(!vrx_transforms_valid(&transforms, 2, 1));
	pthread_t          threads[WORKERS];
	transform_worker_t workers[WORKERS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		workers[i].transforms = &transforms;
		assert(pthread_create(&threads[i], NULL, allocate_transform_worker, &workers[i]) == 0);
	}
	for (int i = 0; i < WORKERS; ++i)
		assert(pthread_join(threads[i], NULL) == 0);
	uint32_t requests;
	uint64_t useful;
	vrx_gring_get_usage(&ring, &requests, &useful);
	assert(requests == WORKERS * ALLOCS);
	assert(useful == WORKERS * ALLOCS * VRX_TRANSFORM_BYTES);
	bool used[WORKERS * ALLOCS] = {0};
	for (int i = 0; i < WORKERS; ++i)
		for (int j = 0; j < ALLOCS; ++j) {
			uint32_t index = workers[i].indices[j];
			assert(index < WORKERS * ALLOCS && !used[index]);
			used[index] = true;
			assert(vrx_transforms_valid(&transforms, index, 1));
		}
	assert(vrx_transforms_valid(&transforms, 0, WORKERS * ALLOCS));
	assert(!vrx_transforms_alloc(&transforms, 1, &matrices));
	vrx_transforms_fini(&transforms);
	vrx_gring_allocator_fini(&ring);
	free(mapped);
}

static void begin_gapped(vrx_t2_sdlgpu_t *backend, vrx_frame_t *frame, vrx_gring_slice_t *a, vrx_gring_slice_t *gap, vrx_gring_slice_t *b)
{
	test_begin(backend, frame);
	assert(vrx_transforms_alloc(&backend->transforms, 1, a));
	assert(vrx_gring_alloc(&backend->ring, VRX_BUFFER_STORAGE, 64, 64, gap));
	assert(vrx_transforms_alloc(&backend->transforms, 1, b));
}

static void test_indexed_batch_compile(void)
{
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 1024}));
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 256);
	vrx_gring_slice_t transform_a, gap, transform_b;
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	assert(!vrx_transforms_valid(&backend.transforms, 1, 1));
	assert(!vrx_transforms_valid(&backend.transforms, 0, 3));
	vrx_gcmd_indexed_t draw = indexed_draw(&backend, transform_a);
	draw.flags              = VRX_GCMD_INDEXED_BATCHABLE;
	draw.geometry.count     = 6;
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	draw.transforms = gap.destination;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	draw.transforms           = transform_a.destination;
	draw.instance_count       = 3;
	draw.transforms.byte_size = 3 * VRX_TRANSFORM_BYTES;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	draw.instance_count    = 1;
	draw.transforms        = transform_a.destination;
	unsigned char *staging = backend.ring.mapped_base;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 1}, &draw));
	draw.transforms = transform_b.destination;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 2}, &draw));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	unsigned draw_count = 0, storage_bind_count = 0;
	uint32_t instance_count = 0, index_list_base = UINT32_MAX;
	for (size_t cursor = 0; cursor < list.head;) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list.buffer + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op.op);
		assert(size && size <= list.head - cursor);
		if (op.op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			++draw_count;
			instance_count = cmd.instance_count;
		} else if (op.op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			index_list_base = cmd.index;
		} else if (op.op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER || op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			assert(cmd.buffer.id == transform_a.destination.buffer.id);
			assert(cmd.slot == (op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER));
			++storage_bind_count;
		}
		cursor += size;
	}
	assert(draw_count == 1 && instance_count == 2 && index_list_base == 12 && storage_bind_count == 2);
	const vrx_instance_record_t *indices =
	(const vrx_instance_record_t *)(staging + index_list_base * sizeof(vrx_instance_record_t));
	assert(indices[0].index == transform_a.destination.byte_offset / sizeof(float[16]));
	assert(indices[1].index == transform_b.destination.byte_offset / sizeof(float[16]));

	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	draw.transforms = transform_a.destination;
	draw.flags      = 0;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 1}, &draw));
	draw.transforms = transform_b.destination;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 2}, &draw));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	draw_count = 0;
	for (size_t cursor = 0; cursor < list.head;) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list.buffer + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op.op);
		assert(size && size <= list.head - cursor);
		draw_count += op.op == VRX_T2OP_DRAW_INDEXED;
		cursor += size;
	}
	assert(draw_count == 2);

	/* Full binding ranges, strides and index formats affect compatibility. */
	assert(vrx_t2_sdlgpu_cancel(&backend));
	test_begin(&backend, &frame);
	assert(vrx_transforms_alloc(&backend.transforms, 1, &transform_a));
	draw.transforms = transform_a.destination;
	draw.flags      = VRX_GCMD_INDEXED_BATCHABLE;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	draw.geometry.vertices.byte_size = 32;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &draw));
	draw.geometry.vertex_stride = 8;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 2}, &draw));
	draw.geometry.index_format = VRX_INDEX_U32;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 3}, &draw));
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &list, mode));
		assert(list.stats.emitted_draws == 4 && !list.stats.batches && list.stats.buffer_changes == 7);
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

/* The first and last matrices come from adjacent allocations. A matching
 * geometry in another arena cannot certify the second packet's range. */
static void test_dense_ranges(void)
{
	vrx_frame_t      frame;
	vrx_t2_sdlgpu_t  backend;
	vrx_t2cmd_list_t list = {0};
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 1, 128}));
	test_backend_init(&backend, 512);
	vrx_gcmd_indexed_t draw = indexed_draw(&backend, (vrx_gring_slice_t){0});
	const struct {
		uint32_t offset, bytes, count;
		bool     valid;
	} cases[] = {
	{0, 128, 2, true}, {64, 64, 1, true}, {0, 192, 1, false}, {128, 64, 1, false},
	{64, 64, 2, false}, {64, 0, 1, false}, {1, 64, 1, false}, {0, 65, 1, false},
	{UINT32_MAX - 63, 128, 1, false}, {64, UINT32_MAX - 63, 1, false}};
	for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
		test_begin(&backend, &frame);
		vrx_gring_slice_t first, second;
		assert(vrx_transforms_alloc(&backend.transforms, 1, &first));
		assert(vrx_transforms_alloc(&backend.transforms, 1, &second));
		memset(first.cpu_ptr, 0, 64);
		memset(second.cpu_ptr, 0, 64);
		draw.transforms     = first.destination;
		draw.instance_count = 1;
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &draw));
		draw.transforms.byte_offset = cases[i].offset;
		draw.transforms.byte_size   = cases[i].bytes;
		draw.instance_count         = cases[i].count;
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 1), (vrx_draw_t){0}, &draw));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode) == cases[i].valid);
			if (cases[i].valid)
				assert(list.stats.instances == 1 + cases[i].count);
			else
				assert(!list.head && !list.stats.input_draws && gpu.mapped);
		}
		assert(vrx_t2_sdlgpu_cancel(&backend));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static void begin_validation(vrx_t2_sdlgpu_t *backend, vrx_frame_t *frame, vrx_gcmd_indexed_t *valid,
vrx_gring_slice_t *transform, vrx_gring_slice_t *gap)
{
	vrx_gring_slice_t later;
	begin_gapped(backend, frame, transform, gap, &later);
	valid->transforms = transform->destination;
}

static void test_validation(void)
{
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 8, 1024}));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 512);
	vrx_gring_slice_t  transform = {0}, gap;
	vrx_gcmd_indexed_t valid     = indexed_draw(&backend, transform);
	vrx_gcmd_indexed_t draw;
/* A valid neighbor in recording order must never certify a different
 * slice or hide a bad per-draw field. Execution reverses this pair. */
#define REJECT(field, value)                                                                            \
	do {                                                                                                \
		begin_validation(&backend, &frame, &valid, &transform, &gap);                                   \
		draw       = valid;                                                                             \
		draw.field = (value);                                                                           \
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &valid)); \
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &draw));              \
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode)                                       \
			assert(!vrx_frame_compile(&frame, &list, mode) && !list.head);                              \
		assert(vrx_t2_sdlgpu_cancel(&backend));                                                         \
	} while (0)
	REJECT(geometry.index_format, 3);
	REJECT(geometry.index_format, VRX_INDEX_NONE);
	REJECT(geometry.indices.byte_size, 5);
	REJECT(geometry.indices.byte_size, UINT32_MAX);
	REJECT(geometry.indices.byte_offset, UINT32_MAX - 1);
	REJECT(geometry.indices.byte_offset, 1);
	REJECT(geometry.indices.buffer, valid.geometry.vertices.buffer);
	REJECT(geometry.vertices.buffer, valid.geometry.indices.buffer);
	REJECT(geometry.vertices.byte_offset, UINT32_MAX - 3);
	REJECT(geometry.vertices.byte_size, 3);
	REJECT(geometry.vertices.byte_offset, 2);
	REJECT(geometry.vertices.byte_size, 0);
	REJECT(geometry.vertex_stride, 0);
	REJECT(geometry.vertex_stride, 3);
	REJECT(geometry.count, UINT32_MAX);
	REJECT(geometry.count, 0);
	REJECT(instance_count, UINT32_MAX);
	REJECT(instance_count, 0);
	REJECT(flags, 4);
	REJECT(transforms.byte_offset, 1);
	REJECT(transforms.byte_size, VRX_TRANSFORM_BYTES - 1);
	REJECT(transforms.byte_size, UINT32_MAX);
	REJECT(transforms, gap.destination);
	REJECT(transforms.byte_size, 3 * VRX_TRANSFORM_BYTES);
	REJECT(transforms.byte_offset, UINT32_MAX - 63);
	REJECT(transforms.byte_size, UINT32_MAX - 63);
	REJECT(geometry.indices.byte_size, 4);
	REJECT(geometry.vertices.byte_size, 65);
	REJECT(geometry.vertices.byte_offset, 4);
	REJECT(geometry.vertices, transform.destination);
#undef REJECT
	begin_validation(&backend, &frame, &valid, &transform, &gap);

	draw                            = valid;
	draw.geometry.indices.buffer.id = UINT64_MAX;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	vrx_gcmd_array_t   array    = array_draw(&backend);
	vrx_buffer_slice_t vertices = array.geometry.vertices;
	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	vrx_gring_slice_t v;
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_VERTEX, 16, 4, &v));
	array.geometry.vertices             = v.destination;
	array.geometry.vertices.byte_offset = 132; /* Past the used partition, within physical capacity. */
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	array.geometry.vertices = vertices;
	array.geometry.count    = UINT32_MAX;
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	array.geometry.count   = 3;
	array.geometry.indices = valid.geometry.indices;
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);

	/* Replay validates the snapshot independently of T1, before unmapping. */
	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	array.geometry.indices = (vrx_buffer_slice_t){0};
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	--list.head;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	++list.head;
	vrx_t2cmd_op_t invalid = {UINT32_MAX};
	memcpy((uint8_t *)list.buffer, &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);

	assert(vrx_t2_sdlgpu_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &valid));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	vrx_instance_record_t *indices = NULL;
	for (size_t cursor = 0; cursor < list.head;) {
		uint8_t       *data = (uint8_t *)list.buffer + cursor;
		vrx_t2cmd_op_t op;
		memcpy(&op, data, sizeof(op));
		size_t width = vrx_t2_op_size(op.op);
		assert(width && width <= list.head - cursor);
		if (op.op == VRX_T2OP_BIND_VERTEX_BUFFER || op.op == VRX_T2OP_BIND_INDEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_bind_buffer_t bad = saved;
			bad.slice.buffer.id ^= UINT64_C(1) << 32;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			bad                 = saved;
			bad.slice.byte_size = 1;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			bad              = saved;
			bad.element_size = 3;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		} else if (op.op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER || op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) {
			vrx_t2cmd_bind_storage_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_bind_storage_t bad = saved;
			bad.buffer                   = v.destination.buffer;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			bad = saved;
			bad.slot ^= 1;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		} else if (op.op == VRX_T2OP_UPLOAD_BUFFER) {
			vrx_t2cmd_upload_buffer_t upload;
			memcpy(&upload, data, sizeof(upload));
			/* Locate the table even when its copy includes the preceding matrices. */
			uint32_t table = 3 * VRX_TRANSFORM_BYTES;
			if (upload.destination.buffer.id == transform.destination.buffer.id &&
			    table >= upload.destination.byte_offset && table - upload.destination.byte_offset < upload.destination.byte_size)
				indices = (vrx_instance_record_t *)(backend.ring.mapped_base + upload.source_offset + (table - upload.destination.byte_offset));
		} else if (op.op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t offset;
			memcpy(&offset, data, sizeof(offset));
			assert(offset.index == 12);
			vrx_t2cmd_instance_index_offset_t bad = {op.op, 0};
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &offset, sizeof(offset));
		} else if (op.op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_draw_t bad = saved;
			bad.count            = UINT32_MAX;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		}
		cursor += width;
	}
	assert(indices);
	indices[0].index = 1;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(gpu.mapped && strstr(SDL_GetError(), "transform index in instance list"));
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

int main(void)
{
	test_recording();
	test_ring();
	test_ring_threads();
	test_transforms();

	test_indexed_batch_compile();
	test_dense_ranges();
	test_validation();
	return 0;
}
