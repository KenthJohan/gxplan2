#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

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
		assert(vrx_gring_alloc(worker->ring, VRX_GRING_VERTEX, 16, 16, &slice));
		worker->offsets[i] = slice.byte_offset;
		memset(slice.cpu_ptr, worker->value, 16);
	}
	return NULL;
}

static void test_ring_threads(void)
{
	vrx_gring_allocator_t ring;
	unsigned char        *mapped = aligned_alloc(256, WORKERS * ALLOCS * 16);
	assert(mapped && vrx_gring_allocator_init(&ring, 0, WORKERS * ALLOCS * 16));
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
	assert(!vrx_gring_allocator_init(&ring, 0, 255));
	assert(vrx_gring_allocator_init(&ring, 0, 512));
	assert(!vrx_gring_alloc(&ring, VRX_GRING_VERTEX, 1, 1, &a));
	assert(!vrx_gring_begin(&ring, VRX_FRAMES_IN_FLIGHT, mapped));
	assert(vrx_gring_begin(&ring, 2, mapped));
	assert(vrx_gring_alloc(&ring, VRX_GRING_VERTEX, 3, 4, &a));
	assert(a.buffer_handle == 0 && a.byte_offset == 1024 && a.cpu_ptr == mapped);
	assert(vrx_gring_alloc(&ring, VRX_GRING_INDEX, 6, 16, &b));
	assert(b.buffer_handle == 1 && b.byte_offset == 1040 && b.cpu_ptr == (char *)mapped + 16);
	assert(vrx_gring_alloc(&ring, VRX_GRING_STORAGE, 64, 64, &a));
	assert(a.buffer_handle == 2 && a.byte_offset == 1088 && a.cpu_ptr == (char *)mapped + 64);
	uint32_t offset, size;
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(offset == 1024 && size == 128);
	assert(!vrx_gring_alloc(&ring, VRX_GRING_VERTEX, 1, 0, &a));
	assert(!vrx_gring_alloc(&ring, VRX_GRING_VERTEX, UINT32_MAX, 16, &a));
	assert(!vrx_gring_alloc(&ring, VRX_GRING_INDEX, 491, 4, &a));
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(size == 128);
	free(mapped);
}

static void test_t2_compile(void)
{
	vrx_stream_t stream;
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	assert(vrx_stream_init(&stream, 2, 2, 1024));
	vrx_gcmd_array_t draw = {.model_matrix = {7}, .vbo_handle = 2, .count = 3, .instance_count = 2};
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream));
	assert(list.head > 2 * sizeof(vrx_t2cmd_op_t));
	assert(vrx_stream_submit_array(&stream, 1, 1, &draw));
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_qsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream));
	assert(!vrx_stream_submit_array(&stream, 2, 0, &draw));
	assert(vrx_t2cmd_compile(&list, &stream));
	vrx_sortentry_t first = stream.sorted[0];
	stream.sorted[0] = stream.sorted[1];
	stream.sorted[1] = first;
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream));
	size_t compiled_size = list.head;
	uint8_t *compiled = malloc(compiled_size);
	assert(compiled);
	memcpy(compiled, list.buffer, compiled_size);
	memset(stream.buckets[0].arena.buffer, 0, stream.buckets[0].arena.head);
	assert(memcmp(compiled, list.buffer, compiled_size) == 0);
	stream.buckets[0].indices[0].tag = 99;
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	size_t capacity = list.capacity;
	uint8_t *buffer = list.buffer;
	assert(vrx_t2cmd_compile(&list, &stream));
	assert(list.buffer == buffer && list.capacity == capacity);
	assert(list.head == 2 * sizeof(vrx_t2cmd_op_t));
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].payload_offset = 1;
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].payload_offset = 1024;
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_rsort(&stream);
	stream.sorted[0].thread_id = 2;
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	draw.count = 0;
	assert(vrx_stream_submit_array(&stream, 0, 0, &draw));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	vrx_gcmd_indexed_t indexed = {.count = 1, .instance_count = 0};
	assert(vrx_stream_submit_indexed(&stream, 1, 0, &indexed));
	vrx_stream_qsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	indexed.count = 0;
	indexed.instance_count = 1;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &indexed));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	assert(!vrx_t2cmd_compile(&list, NULL) && list.head == 0);
	free(compiled);
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
}

static bool submit_test_stream(vrx_t2_sdlgpu_t *backend, vrx_t2cmd_list_t *list, vrx_stream_t *stream)
{
	vrx_stream_rsort(stream);
	assert(vrx_t2cmd_compile(list, stream));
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
	static alignas(256) unsigned char staging[256];
	SDL_GPUGraphicsPipeline *pipeline = (SDL_GPUGraphicsPipeline *)&backend;
	backend.pipelines                 = &pipeline;
	backend.pipeline_count            = 1;
	vrx_sdlgpu_material_t material    = {0};
	backend.materials                 = &material;
	backend.material_count            = 1;
	assert(vrx_gring_allocator_init(&backend.ring, 0, sizeof(staging)));
	backend.buffers[0] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_VERTEX, 0};
	backend.buffers[1] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_INDEX, 2};
	backend.buffers[2] = (vrx_sdlgpu_buffer_t){(SDL_GPUBuffer *)&backend, sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, 0};
	assert(vrx_gring_begin(&backend.ring, 0, staging));
	vrx_gring_slice_t transform;
	assert(vrx_gring_alloc(&backend.ring, VRX_GRING_STORAGE, sizeof(float[16]), 64, &transform));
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
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "transform index"));
	vrx_stream_clear(&stream);
	draw.transform_index = 0;
	draw.instance_count = 2;
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "transform range"));
	vrx_stream_clear(&stream);
	draw.instance_count = 1;
	vrx_gcmd_array_t array = {.vbo_handle = 3, .count = 0, .instance_count = 1};
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream) && list.head == 0);
	vrx_stream_clear(&stream);
	array.count      = 3;
	array.vbo_handle = 4;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	assert(!submit_test_stream(&backend, &list, &stream));
	assert(strstr(SDL_GetError(), "vertex buffer or draw count"));
	vrx_stream_clear(&stream);
	assert(vrx_stream_submit_indexed(&stream, 0, 0, &draw));
	stream.buckets[0].indices[0].tag = 99;
	vrx_stream_rsort(&stream);
	assert(!vrx_t2cmd_compile(&list, &stream));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(strstr(SDL_GetError(), "command list"));
	assert(backend.frame_active);
	vrx_stream_clear(&stream);
	array.vbo_handle = 3;
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream));
	size_t size = list.head;
	list.head--;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(backend.frame_active && strstr(SDL_GetError(), "command list"));
	list.head = size;
	vrx_t2cmd_op_t invalid = {UINT32_MAX};
	memcpy(list.buffer, &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(backend.frame_active && strstr(SDL_GetError(), "command list"));
	vrx_t2cmd_list_free(&list);
	vrx_stream_fini(&stream);
}

int main(void)
{
	test_stream();
	test_ring();
	test_ring_threads();
	test_t2_compile();
	test_validation();
	return 0;
}
