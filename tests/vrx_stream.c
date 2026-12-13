#include "vrx_test_gpu.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static bool compile_stream(vrx_t2_sdlgpu_t *backend, vrx_t2cmd_list_t *list, const vrx_stream_t *stream)
{
	return vrx_t2cmd_compile(list, stream, &backend->ring, &backend->transforms, VRX_COMPILE_OPTIMIZED);
}

static vrx_gcmd_array_t array_draw(vrx_t2_sdlgpu_t *backend)
{
	return (vrx_gcmd_array_t){
		.geometry = {.vertices = {test_buffer(backend, VRX_BUFFER_VERTEX, 64), 0, 64}, .vertex_stride = 4, .count = 3},
		.instance_count = 1,
	};
}

static vrx_gcmd_indexed_t indexed_draw(vrx_t2_sdlgpu_t *backend, vrx_gring_slice_t matrices)
{
	return (vrx_gcmd_indexed_t){
		.geometry = {
			.vertices = {test_buffer(backend, VRX_BUFFER_VERTEX, 64), 0, 64},
			.indices = {test_buffer(backend, VRX_BUFFER_INDEX, 64), 0, 64},
			.vertex_stride = 4, .index_format = VRX_INDEX_U16, .count = 3,
		},
		.transforms = matrices.destination,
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
	vrx_frame_limits_t limits = test_limits(WORKERS * ALLOCS * 16);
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

static void test_stream(void)
{
	assert(sizeof(vrx_sortentry_t) == 16);
	assert(alignof(vrx_sortentry_t) == 16);
	vrx_stream_t stream;
	assert(!vrx_stream_init(&stream, 0, 8, 1024));
	assert(vrx_stream_init(&stream, 2, 4, 1024));
	assert((uintptr_t)stream.sorted % 64 == 0 && (uintptr_t)stream.scratch % 64 == 0);
	assert((uintptr_t)stream.buckets[0].indices % 64 == 0);
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 256);
	test_begin(&backend, &stream);
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, 1, &matrices));
	vrx_gcmd_indexed_t draw = indexed_draw(&backend, matrices);
	vrx_gcmd_array_t array = array_draw(&backend);
	array.geometry.count = 7;
	array.instance_count = 4;
	uint64_t           keys[] = {
    VRX_KEY_MAKE(255, 65535, 65535, 0),
    VRX_KEY_MAKE(0, 0, 0, 5),
    VRX_KEY_MAKE(1, 0, 0, 0),
    VRX_KEY_MAKE(0, 0, 0, 5),
    };
	assert(vrx_stream_submit_indexed(&stream, 0, keys[0], &draw));
	assert(vrx_stream_submit_array(&stream, 0, keys[1], &array));
	assert(vrx_stream_submit_indexed(&stream, 1, keys[2], &draw));
	assert(vrx_stream_submit_array(&stream, 1, keys[3], &array));
	assert(!vrx_stream_submit_indexed(&stream, 2, 0, &draw));
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, NULL));
	assert(!vrx_stream_submit_array(&stream, 2, 0, &array));
	assert(!vrx_stream_submit_array(&stream, 0, 0, NULL));
	vrx_stream_rsort(&stream);
	assert(stream.sorted_count == 4);
	assert(stream.sorted[0].key == keys[1] && stream.sorted[0].thread_id == 0);
	assert(stream.sorted[1].key == keys[3] && stream.sorted[1].thread_id == 1);
	assert(stream.sorted[2].key == keys[2]);
	assert(stream.sorted[3].key == keys[0]);
	assert(stream.sorted[0].tag == VRX_GCMD_TAG_ARRAY);
	assert(stream.sorted[1].tag == VRX_GCMD_TAG_ARRAY);
	assert(stream.sorted[2].tag == VRX_GCMD_TAG_INDEXED);
	assert(stream.sorted[3].tag == VRX_GCMD_TAG_INDEXED);
	assert(((vrx_gcmd_array_t *)vrx_stream_payload(&stream, stream.sorted[0]))->geometry.count == 7);
	assert(((vrx_gcmd_array_t *)vrx_stream_payload(&stream, stream.sorted[1]))->instance_count == 4);
	assert(((vrx_gcmd_indexed_t *)vrx_stream_payload(&stream, stream.sorted[2]))->geometry.count == 3);
	vrx_stream_clear(&stream);
	assert(stream.sorted_count == 0);
	for (int i = 0; i < 4; ++i)
		assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_fini(&stream);
	assert(vrx_stream_init(&stream, 1, 1, sizeof(draw) - 1));
	assert(vrx_stream_begin(&stream, backend.resources));
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_fini(&stream);
	assert(vrx_stream_init(&stream, 1, 1, sizeof(array) - 1));
	assert(vrx_stream_begin(&stream, backend.resources));
	assert(!vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_fini(&stream);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static void test_ring(void)
{
	vrx_gring_allocator_t ring;
	vrx_gring_slice_t     a, b;
	void                 *mapped = aligned_alloc(256, 512);
	assert(mapped);
	vrx_frame_limits_t limits = test_limits(512);
	limits.index_bytes = 255;
	assert(!vrx_gring_allocator_init(&ring, &limits));
	limits.index_bytes = 256;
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
	uint32_t indices[ALLOCS];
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
	void *mapped = aligned_alloc(256, CAPACITY);
	vrx_gring_allocator_t ring;
	vrx_transforms_t transforms = {0};
	vrx_frame_limits_t limits = test_limits(CAPACITY);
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
	pthread_t threads[WORKERS];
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

static void test_t2_compile(void)
{
	vrx_stream_t stream;
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	assert(vrx_stream_init(&stream, 2, 2, 1024));
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 256);
	test_begin(&backend, &stream);
	vrx_gcmd_array_t draw = array_draw(&backend);
	draw.model_matrix[0] = 7;
	draw.instance_count = 2;
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	assert(compile_stream(&backend, &list, &stream));
	assert(list.head > 2 * sizeof(vrx_t2cmd_op_t));
	assert(vrx_stream_submit_array(&stream, 1, 1, &draw));
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_qsort(&stream);
	assert(compile_stream(&backend, &list, &stream));
	assert(!vrx_stream_submit_array(&stream, 2, 0, &draw));
	assert(compile_stream(&backend, &list, &stream));
	vrx_sortentry_t first = stream.sorted[0];
	stream.sorted[0] = stream.sorted[1];
	stream.sorted[1] = first;
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	assert(compile_stream(&backend, &list, &stream));
	size_t compiled_size = list.head;
	uint8_t *compiled = malloc(compiled_size);
	assert(compiled);
	memcpy(compiled, list.buffer, compiled_size);
	memset(stream.buckets[0].arena.buffer, 0, stream.buckets[0].arena.head);
	assert(memcmp(compiled, list.buffer, compiled_size) == 0);
	stream.buckets[0].indices[0].tag = 99;
	vrx_stream_rsort(&stream);
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	size_t capacity = list.capacity;
	uint8_t *buffer = list.buffer;
	assert(compile_stream(&backend, &list, &stream));
	assert(list.buffer == buffer && list.capacity == capacity);
	assert(list.head == 2 * sizeof(vrx_t2cmd_op_t));
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].payload_offset = 1;
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].payload_offset = 1024;
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].thread_id = 2;
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	draw.geometry.count = 0;
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, 1, &matrices));
	vrx_gcmd_indexed_t indexed = indexed_draw(&backend, matrices);
	indexed.instance_count = 0;
	assert(vrx_stream_submit_indexed(&stream, 1, 0, &indexed));
	vrx_stream_qsort(&stream);
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	indexed.geometry.count = 0;
	indexed.instance_count = 1;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &indexed));
	vrx_stream_rsort(&stream);
	assert(!compile_stream(&backend, &list, &stream) && list.head == 0);
	assert(!compile_stream(&backend, &list, NULL) && list.head == 0);
	free(compiled);
	assert(vrx_t2_sdlgpu_fini(&backend));
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
}

static void test_indexed_batch_compile(void)
{
	vrx_stream_t stream;
	assert(vrx_stream_init(&stream, 1, 4, 1024));
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 256);
	test_begin(&backend, &stream);
	unsigned char *staging = backend.ring.mapped_base;
	vrx_gring_slice_t transform_a, gap, transform_b;
	assert(vrx_transforms_alloc(&backend.transforms, 1, &transform_a));
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_STORAGE, sizeof(float[16]), 64, &gap));
	assert(vrx_transforms_alloc(&backend.transforms, 1, &transform_b));
	assert(!vrx_transforms_valid(&backend.transforms, 1, 1));
	assert(!vrx_transforms_valid(&backend.transforms, 0, 3));
	vrx_gcmd_indexed_t draw = indexed_draw(&backend, transform_a);
	draw.flags = VRX_GCMD_INDEXED_BATCHABLE;
	draw.geometry.count = 6;
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	draw.transforms = gap.destination;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	vrx_stream_clear(&stream);
	draw.transforms = transform_a.destination;
	draw.instance_count = 3;
	draw.transforms.byte_size = 3 * VRX_TRANSFORM_BYTES;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	vrx_stream_clear(&stream);
	draw.instance_count = 1;
	draw.transforms.byte_size = VRX_TRANSFORM_BYTES;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &draw));
	draw.transforms = transform_b.destination;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 2), &draw));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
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
	const vrx_t2_instance_index_t *indices =
	    (const vrx_t2_instance_index_t *)(staging + index_list_base * sizeof(vrx_t2_instance_index_t));
	assert(indices[0].index == transform_a.destination.byte_offset / sizeof(float[16]));
	assert(indices[1].index == transform_b.destination.byte_offset / sizeof(float[16]));

	vrx_stream_clear(&stream);
	draw.transforms = transform_a.destination;
	draw.flags = 0;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &draw));
	draw.transforms = transform_b.destination;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 2), &draw));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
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
	test_begin(&backend, &stream);
	assert(vrx_transforms_alloc(&backend.transforms, 1, &transform_a));
	draw.transforms = transform_a.destination;
	draw.flags = VRX_GCMD_INDEXED_BATCHABLE;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	draw.geometry.vertices.byte_size = 32;
	assert(vrx_stream_submit_indexed(&stream, 0, 1, &draw));
	draw.geometry.vertex_stride = 8;
	assert(vrx_stream_submit_indexed(&stream, 0, 2, &draw));
	draw.geometry.index_format = VRX_INDEX_U32;
	assert(vrx_stream_submit_indexed(&stream, 0, 3, &draw));
	vrx_stream_rsort(&stream);
	assert(compile_stream(&backend, &list, &stream));
	assert(list.stats.emitted_draws == 4 && !list.stats.batches);
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static bool compile_indexed(vrx_t2_sdlgpu_t *backend, vrx_t2cmd_list_t *list, vrx_stream_t *stream,
    const vrx_gcmd_indexed_t *draw)
{
	vrx_stream_clear(stream);
	assert(vrx_stream_submit_indexed(stream, 0, 0, draw));
	vrx_stream_rsort(stream);
	return compile_stream(backend, list, stream);
}

static void test_validation(void)
{
	vrx_stream_t stream;
	assert(vrx_stream_init(&stream, 1, 8, 1024));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 512);
	test_begin(&backend, &stream);
	vrx_gring_slice_t transform, gap, later_transform;
	assert(vrx_transforms_alloc(&backend.transforms, 1, &transform));
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_STORAGE, VRX_TRANSFORM_BYTES, VRX_TRANSFORM_BYTES, &gap));
	assert(vrx_transforms_alloc(&backend.transforms, 1, &later_transform));
	vrx_gcmd_indexed_t valid = indexed_draw(&backend, transform);
	vrx_gcmd_indexed_t draw = valid;

#define REJECT(field, value) do { \
	draw = valid; \
	draw.field = (value); \
	assert(!compile_indexed(&backend, &list, &stream, &draw) && !list.head); \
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
	REJECT(flags, 2);
	REJECT(transforms.byte_offset, 1);
	REJECT(transforms.byte_size, VRX_TRANSFORM_BYTES - 1);
	REJECT(transforms.byte_size, UINT32_MAX);
	REJECT(transforms, gap.destination);
	REJECT(geometry.vertices, transform.destination);
#undef REJECT

	draw = valid;
	draw.geometry.indices.buffer.id = UINT64_MAX;
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_gcmd_array_t array = array_draw(&backend);
	vrx_buffer_slice_t vertices = array.geometry.vertices;
	vrx_stream_clear(&stream);
	vrx_gring_slice_t v;
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_VERTEX, 16, 4, &v));
	array.geometry.vertices = v.destination;
	array.geometry.vertices.byte_offset = 132; /* Past the used partition, within physical capacity. */
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(!compile_stream(&backend, &list, &stream));
	vrx_stream_clear(&stream);
	array.geometry.vertices = vertices;
	array.geometry.count = UINT32_MAX;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(!compile_stream(&backend, &list, &stream));
	vrx_stream_clear(&stream);
	array.geometry.count = 3;
	array.geometry.indices = valid.geometry.indices;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(!compile_stream(&backend, &list, &stream));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);

	/* Replay validates the snapshot independently of T1, before unmapping. */
	vrx_stream_clear(&stream);
	array.geometry.indices = (vrx_buffer_slice_t){0};
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(compile_stream(&backend, &list, &stream));
	--list.head;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	++list.head;
	vrx_t2cmd_op_t invalid = {UINT32_MAX};
	memcpy(list.buffer, &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);

	assert(compile_indexed(&backend, &list, &stream, &valid));
	vrx_t2_instance_index_t *indices = NULL;
	for (size_t cursor = 0; cursor < list.head;) {
		uint8_t *data = list.buffer + cursor;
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
			bad = saved;
			bad.slice.byte_size = 1;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			bad = saved;
			bad.element_size = 3;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		} else if (op.op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER || op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) {
			vrx_t2cmd_bind_storage_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_bind_storage_t bad = saved;
			bad.buffer = v.destination.buffer;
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
			if (upload.destination.buffer.id == transform.destination.buffer.id)
				indices = (vrx_t2_instance_index_t *)(backend.ring.mapped_base + upload.source_offset);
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
			bad.count = UINT32_MAX;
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
	vrx_stream_fini(&stream);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

/* A near red layer over a far blue layer (both half opaque).
 * The reverse order changes the red channel from 0.5 to 0.25. */
static float composite_red(const vrx_stream_t *stream)
{
	float red = 0;
	for (size_t i = 0; i < stream->sorted_count; ++i)
		red = 0.5f * (red + (VRX_KEY_GET_MATERIAL(stream->sorted[i].key) == 0));
	return red;
}

static void test_transparent_order(void)
{
	vrx_stream_t stream;
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	assert(vrx_stream_init(&stream, 2, 4, 1024));
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 256);
	test_begin(&backend, &stream);
	vrx_gcmd_array_t draw = array_draw(&backend);
	for (unsigned pipe = 0; pipe < 2; ++pipe) {
		vrx_stream_clear(&stream);
		assert(vrx_stream_submit_array(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &draw));
		assert(vrx_stream_submit_array(&stream, 1, VRX_KEY_MAKE(0, pipe, 1, 0), &draw));
		vrx_stream_rsort(&stream);
		assert(composite_red(&stream) == 0.25f); /* Known state-first inversion. */
		vrx_stream_sort_ranked(&stream);
		assert(composite_red(&stream) == 0.5f);
		assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_REFERENCE));
		assert(list.stats.emitted_draws == 2 && list.stats.batch_ns == 0);
		assert(compile_stream(&backend, &list, &stream));
		assert(list.stats.input_draws == 2 && list.stats.instances == 2);
		assert(vrx_stream_submit_array(&stream, 1, VRX_KEY_MAKE(0, 1, 0, 1), &draw));
		vrx_stream_sort_ranked(&stream);
		assert(!compile_stream(&backend, &list, &stream));
		assert(list.head == 0 && !list.stats.input_draws && !list.stats.emitted_draws);
	}
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

int main(void)
{
	test_stream();
	test_ring();
	test_ring_threads();
	test_transforms();
	test_transparent_order();
	test_t2_compile();
	test_indexed_batch_compile();
	test_validation();
	return 0;
}
