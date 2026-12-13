#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static bool compile_without_ring(vrx_t2cmd_list_t *list, const vrx_stream_t *stream)
{
	return vrx_t2cmd_compile(list, stream, NULL, NULL, VRX_COMPILE_OPTIMIZED);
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
		assert(vrx_gring_alloc(worker->ring, 16, 16, &slice));
		worker->offsets[i] = slice.byte_offset;
		memset(slice.cpu_ptr, worker->value, 16);
	}
	return NULL;
}

static void test_ring_threads(void)
{
	vrx_gring_allocator_t ring;
	unsigned char        *mapped = aligned_alloc(256, WORKERS * ALLOCS * 16);
	assert(mapped && vrx_gring_allocator_init(&ring, WORKERS * ALLOCS * 16));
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
	uint32_t offset, size;
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(offset == 0 && size == WORKERS * ALLOCS * 16);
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
	vrx_gcmd_indexed_t draw   = {.count = 3, .ibo_handle = 3, .instance_count = 1};
	vrx_gcmd_array_t   array  = {.count = 7, .vbo_handle = 2, .instance_count = 4};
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
	assert(((vrx_gcmd_array_t *)vrx_stream_payload(&stream, stream.sorted[0]))->count == 7);
	assert(((vrx_gcmd_array_t *)vrx_stream_payload(&stream, stream.sorted[1]))->instance_count == 4);
	assert(((vrx_gcmd_indexed_t *)vrx_stream_payload(&stream, stream.sorted[2]))->count == 3);
	vrx_stream_clear(&stream);
	assert(stream.sorted_count == 0);
	for (int i = 0; i < 4; ++i)
		assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_fini(&stream);
	assert(vrx_stream_init(&stream, 1, 1, sizeof(draw) - 1));
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_fini(&stream);
	assert(vrx_stream_init(&stream, 1, 1, sizeof(array) - 1));
	assert(!vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_fini(&stream);
}

static void test_ring(void)
{
	vrx_gring_allocator_t ring;
	vrx_gring_slice_t     a, b;
	void                 *mapped = aligned_alloc(256, 512);
	assert(mapped);
	assert(!vrx_gring_allocator_init(&ring, 255));
	assert(vrx_gring_allocator_init(&ring, 512));
	assert(!vrx_gring_alloc(&ring, 1, 1, &a));
	assert(!vrx_gring_begin(&ring, VRX_FRAMES_IN_FLIGHT, mapped));
	assert(vrx_gring_begin(&ring, 2, mapped));
	assert(vrx_gring_alloc(&ring, 3, 4, &a));
	assert(a.byte_offset == 1024 && a.cpu_ptr == mapped);
	assert(vrx_gring_alloc(&ring, 6, 16, &b));
	assert(b.byte_offset == 1040 && b.cpu_ptr == (char *)mapped + 16);
	assert(vrx_gring_alloc(&ring, 64, 64, &a));
	assert(a.byte_offset == 1088 && a.cpu_ptr == (char *)mapped + 64);
	uint32_t offset, size;
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(offset == 1024 && size == 128);
	assert(!vrx_gring_alloc(&ring, 1, 0, &a));
	assert(!vrx_gring_alloc(&ring, UINT32_MAX, 16, &a));
	assert(!vrx_gring_alloc(&ring, 491, 4, &a));
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(size == 128);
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
		worker->indices[i] = slice.byte_offset / VRX_TRANSFORM_BYTES;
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
	assert(mapped && vrx_gring_allocator_init(&ring, CAPACITY));
	assert(vrx_transforms_init(&transforms, &ring));
	assert(!vrx_transforms_alloc(&transforms, 1, NULL));
	assert(vrx_transforms_begin(&transforms, 2, mapped));
	vrx_gring_slice_t geometry, generic, matrices;
	assert(vrx_gring_alloc(&ring, 1, 1, &geometry));
	assert(vrx_gring_alloc(&ring, 64, 64, &generic));
	assert(vrx_transforms_alloc(&transforms, 2, &matrices));
	uint32_t base = matrices.byte_offset / VRX_TRANSFORM_BYTES;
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
	free(mapped);
}

static void test_t2_compile(void)
{
	vrx_stream_t stream;
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	assert(vrx_stream_init(&stream, 2, 2, 1024));
	vrx_gcmd_array_t draw = {.model_matrix = {7}, .vbo_handle = 2, .count = 3, .instance_count = 2};
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	assert(compile_without_ring(&list, &stream));
	assert(list.head > 2 * sizeof(vrx_t2cmd_op_t));
	assert(vrx_stream_submit_array(&stream, 1, 1, &draw));
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_qsort(&stream);
	assert(compile_without_ring(&list, &stream));
	assert(!vrx_stream_submit_array(&stream, 2, 0, &draw));
	assert(compile_without_ring(&list, &stream));
	vrx_sortentry_t first = stream.sorted[0];
	stream.sorted[0] = stream.sorted[1];
	stream.sorted[1] = first;
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	assert(compile_without_ring(&list, &stream));
	size_t compiled_size = list.head;
	uint8_t *compiled = malloc(compiled_size);
	assert(compiled);
	memcpy(compiled, list.buffer, compiled_size);
	memset(stream.buckets[0].arena.buffer, 0, stream.buckets[0].arena.head);
	assert(memcmp(compiled, list.buffer, compiled_size) == 0);
	stream.buckets[0].indices[0].tag = 99;
	vrx_stream_rsort(&stream);
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	size_t capacity = list.capacity;
	uint8_t *buffer = list.buffer;
	assert(compile_without_ring(&list, &stream));
	assert(list.buffer == buffer && list.capacity == capacity);
	assert(list.head == 2 * sizeof(vrx_t2cmd_op_t));
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].payload_offset = 1;
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].payload_offset = 1024;
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].thread_id = 2;
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	draw.count = 0;
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	vrx_gcmd_indexed_t indexed = {.count = 1, .instance_count = 0};
	assert(vrx_stream_submit_indexed(&stream, 1, 0, &indexed));
	vrx_stream_qsort(&stream);
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	indexed.count = 0;
	indexed.instance_count = 1;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &indexed));
	vrx_stream_rsort(&stream);
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	assert(!compile_without_ring(&list, NULL) && list.head == 0);
	free(compiled);
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
}

static void test_indexed_batch_compile(void)
{
	static alignas(256) unsigned char staging[256];
	vrx_stream_t stream;
	assert(vrx_stream_init(&stream, 1, 4, 1024));
	vrx_gring_allocator_t ring;
	assert(vrx_gring_allocator_init(&ring, sizeof(staging)));
	vrx_transforms_t transforms;
	assert(vrx_transforms_init(&transforms, &ring));
	assert(vrx_transforms_begin(&transforms, 0, staging));
	vrx_gring_slice_t transform_a, gap, transform_b;
	assert(vrx_transforms_alloc(&transforms, 1, &transform_a));
	assert(vrx_gring_alloc(&ring, sizeof(float[16]), 64, &gap));
	assert(vrx_transforms_alloc(&transforms, 1, &transform_b));
	assert(!vrx_transforms_valid(&transforms, 1, 1));
	assert(!vrx_transforms_valid(&transforms, 0, 3));
	(void)gap;
	vrx_gcmd_indexed_t draw = {
	.vbo_handle = 3,
	.ibo_handle = 4,
	.count = 6,
	.instance_count = 1,
	.transform_index = transform_a.byte_offset / sizeof(float[16]),
	.flags = VRX_GCMD_INDEXED_BATCHABLE,
	};
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	draw.transform_index = gap.byte_offset / VRX_TRANSFORM_BYTES;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream, &ring, &transforms, VRX_COMPILE_OPTIMIZED));
	vrx_stream_clear(&stream);
	draw.transform_index = transform_a.byte_offset / VRX_TRANSFORM_BYTES;
	draw.instance_count = 3;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream, &ring, &transforms, VRX_COMPILE_OPTIMIZED));
	vrx_stream_clear(&stream);
	draw.instance_count = 1;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &draw));
	draw.transform_index = transform_b.byte_offset / sizeof(float[16]);
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 2), &draw));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &ring, &transforms, VRX_COMPILE_OPTIMIZED));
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
		} else if (op.op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER) {
			vrx_t2cmd_bind_handle_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			assert(cmd.handle == VRX_DYNAMIC_STORAGE_BUFFER);
			++storage_bind_count;
		} else if (op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			assert(cmd.handle == VRX_DYNAMIC_STORAGE_BUFFER && cmd.slot == 1);
			++storage_bind_count;
		}
		cursor += size;
	}
	assert(draw_count == 1 && instance_count == 2 && index_list_base == 12 && storage_bind_count == 2);
	const vrx_t2_instance_index_t *indices =
	    (const vrx_t2_instance_index_t *)(staging + index_list_base * sizeof(vrx_t2_instance_index_t));
	assert(indices[0].index == transform_a.byte_offset / sizeof(float[16]));
	assert(indices[1].index == transform_b.byte_offset / sizeof(float[16]));

	vrx_stream_clear(&stream);
	draw.transform_index = transform_a.byte_offset / sizeof(float[16]);
	draw.flags = 0;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &draw));
	draw.transform_index = transform_b.byte_offset / sizeof(float[16]);
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 2), &draw));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &ring, &transforms, VRX_COMPILE_OPTIMIZED));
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
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
	vrx_transforms_fini(&transforms);
}

static bool submit_test_stream(vrx_t2_sdlgpu_t *backend, vrx_t2cmd_list_t *list, vrx_stream_t *stream)
{
	vrx_stream_rsort(stream);
	assert(vrx_t2cmd_compile(list, stream, &backend->ring, &backend->transforms, VRX_COMPILE_OPTIMIZED));
	return vrx_t2_sdlgpu_submit(backend, list);
}

static void test_validation(void)
{
	vrx_stream_t stream;
	assert(vrx_stream_init(&stream, 1, 8, 1024));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_t2_sdlgpu_t backend      = {0};
	backend.device                    = (SDL_GPUDevice *)&backend;
	backend.frame_active              = true;
	static alignas(256) unsigned char staging[512];
	SDL_GPUGraphicsPipeline *pipeline = (SDL_GPUGraphicsPipeline *)&backend;
	backend.pipelines                 = &pipeline;
	backend.pipeline_count            = 1;
	vrx_sdlgpu_material_t material    = {0};
	backend.materials                 = &material;
	backend.material_count            = 1;
	for (uint16_t handle = 0; handle < VRX_DYNAMIC_BUFFER_COUNT; ++handle)
		assert(!vrx_t2_sdlgpu_register_buffer(&backend, handle, (SDL_GPUBuffer *)&backend,
		    64, SDL_GPU_BUFFERUSAGE_VERTEX, 0));
	assert(vrx_t2_sdlgpu_register_buffer(&backend, VRX_DYNAMIC_BUFFER_COUNT, (SDL_GPUBuffer *)&backend,
	    64, SDL_GPU_BUFFERUSAGE_VERTEX, 0));
	assert(vrx_gring_allocator_init(&backend.ring, sizeof(staging)));
	assert(vrx_transforms_init(&backend.transforms, &backend.ring));
	backend.buffers[0] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_VERTEX, 0};
	backend.buffers[1] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_INDEX, 2};
	backend.buffers[2] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, 0};
	assert(vrx_transforms_begin(&backend.transforms, 0, staging));
	vrx_gring_slice_t transform, gap, later_transform;
	assert(vrx_transforms_alloc(&backend.transforms, 1, &transform));
	assert(vrx_gring_alloc(&backend.ring, VRX_TRANSFORM_BYTES, VRX_TRANSFORM_BYTES, &gap));
	assert(vrx_transforms_alloc(&backend.transforms, 1, &later_transform));
	backend.buffers[3] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, 64, SDL_GPU_BUFFERUSAGE_VERTEX, 0};
	backend.buffers[4] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, 64, SDL_GPU_BUFFERUSAGE_INDEX, 3};
	vrx_gcmd_indexed_t draw = {
	.vbo_handle = 3,
	.ibo_handle = 4,
	.count = 3,
	.instance_count = 1,
	.transform_index = transform.byte_offset / sizeof(float[16]),
	};
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "index buffer"));
	vrx_stream_clear(&stream);
	backend.buffers[4].index_size = 4;
	backend.buffers[4].size       = 8;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "index buffer"));
	vrx_stream_clear(&stream);
	draw.ibo_handle = UINT16_MAX;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "index buffer"));
	vrx_stream_clear(&stream);
	draw.ibo_handle        = 4;
	draw.index_byte_offset = 1;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "index buffer"));
	vrx_stream_clear(&stream);
	backend.buffers[4].size = 64;
	draw.index_byte_offset = 0;
	draw.transform_index = 1;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	vrx_stream_clear(&stream);
	draw.transform_index = 0;
	draw.instance_count = 2;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	vrx_stream_clear(&stream);
	draw.instance_count = 1;
	vrx_gcmd_array_t array = {.vbo_handle = 3, .count = 0, .instance_count = 1};
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(!compile_without_ring(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	array.count      = 3;
	array.vbo_handle = VRX_DYNAMIC_VERTEX_BUFFER;
	array.vertex_byte_offset = sizeof(staging) - 1;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "vertex buffer or draw count"));
	vrx_stream_clear(&stream);
	array.vertex_byte_offset = 0;
	array.vbo_handle = 4;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "vertex buffer or draw count"));
	vrx_stream_clear(&stream);
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	stream.buckets[0].indices[0].tag = 99;
	vrx_stream_rsort(&stream);
	assert(!compile_without_ring(&list, &stream));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(strstr(SDL_GetError(), "command list"));
	assert(backend.frame_active);
	vrx_stream_clear(&stream);
	array.vbo_handle = 3;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(compile_without_ring(&list, &stream));
	size_t size = list.head;
	list.head--;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(backend.frame_active && strstr(SDL_GetError(), "command list"));
	list.head = size;
	vrx_t2cmd_op_t invalid = {UINT32_MAX};
	memcpy(list.buffer, &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(backend.frame_active && strstr(SDL_GetError(), "command list"));
	vrx_stream_clear(&stream);
	vrx_gcmd_indexed_t indexed = {
	.vbo_handle = 3,
	.ibo_handle = 4,
	.count = 3,
	.instance_count = 1,
	.transform_index = 0,
	};
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &indexed));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	for (size_t cursor = 0; cursor < list.head;) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list.buffer + cursor, sizeof(op));
		size_t op_size = vrx_t2_op_size(op.op);
		assert(op_size && op_size <= list.head - cursor);
		if (op.op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t offset;
			memcpy(&offset, list.buffer + cursor, sizeof(offset));
			vrx_t2_instance_index_t *indices = (vrx_t2_instance_index_t *)(staging +
			    offset.index * sizeof(vrx_t2_instance_index_t));
			indices[0].index = 1;
			break;
		}
		cursor += op_size;
	}
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(backend.frame_active && strstr(SDL_GetError(), "transform index in instance list"));
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
	vrx_transforms_fini(&backend.transforms);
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
	vrx_gcmd_array_t draw = {.count = 3, .instance_count = 1};
	for (unsigned pipe = 0; pipe < 2; ++pipe) {
		vrx_stream_clear(&stream);
		assert(vrx_stream_submit_array(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &draw));
		assert(vrx_stream_submit_array(&stream, 1, VRX_KEY_MAKE(0, pipe, 1, 0), &draw));
		vrx_stream_rsort(&stream);
		assert(composite_red(&stream) == 0.25f); /* Known state-first inversion. */
		vrx_stream_sort_ranked(&stream);
		assert(composite_red(&stream) == 0.5f);
		assert(vrx_t2cmd_compile(&list, &stream, NULL, NULL, VRX_COMPILE_REFERENCE));
		assert(list.stats.emitted_draws == 2 && list.stats.batch_ns == 0);
		assert(compile_without_ring(&list, &stream));
		assert(list.stats.input_draws == 2 && list.stats.instances == 2);
		assert(vrx_stream_submit_array(&stream, 1, VRX_KEY_MAKE(0, 1, 0, 1), &draw));
		vrx_stream_sort_ranked(&stream);
		assert(!compile_without_ring(&list, &stream));
		assert(list.head == 0 && !list.stats.input_draws && !list.stats.emitted_draws);
	}
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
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
