#include <vrx/vrx_gring.h>
#include <assert.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

enum { WORKERS = 4, ALLOCS = 128 };

typedef struct {
	vrx_gring_allocator_t *ring;
	uint32_t offsets[ALLOCS];
	unsigned char value;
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
	unsigned char *mapped = aligned_alloc(256, WORKERS * ALLOCS * 16);
	assert(mapped && vrx_gring_allocator_init(&ring, WORKERS * ALLOCS * 16));
	assert(vrx_gring_begin(&ring, 0, mapped));
	pthread_t threads[WORKERS];
	worker_t workers[WORKERS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		workers[i].ring = &ring;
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

static void test_ring(void)
{
	vrx_gring_allocator_t ring;
	vrx_gring_slice_t a, b;
	void *mapped = aligned_alloc(256, 512);
	assert(mapped);
	assert(!vrx_gring_allocator_init(&ring, 255));
	assert(vrx_gring_allocator_init(&ring, 512));
	assert(!vrx_gring_alloc(&ring, 1, 1, &a));
	assert(!vrx_gring_begin(&ring, VRX_FRAMES_IN_FLIGHT, mapped));
	assert(vrx_gring_begin(&ring, 2, mapped));
	uint64_t generation = ring.generation;
	assert(vrx_gring_alloc(&ring, 3, 4, &a));
	assert(a.byte_offset == 0 && a.cpu_ptr == mapped);
	assert(vrx_gring_alloc(&ring, 6, 16, &b));
	assert(b.byte_offset == 16 && b.cpu_ptr == (char *)mapped + 16);
	assert(vrx_gring_alloc(&ring, 64, 64, &a));
	assert(a.byte_offset == 64 && a.cpu_ptr == (char *)mapped + 64);
	uint32_t offset, size;
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(offset == 0 && size == 128);
	assert(!vrx_gring_alloc(&ring, 1, 0, &a));
	assert(!vrx_gring_alloc(&ring, UINT32_MAX, 16, &a));
	assert(!vrx_gring_alloc(&ring, 491, 4, &a));
	vrx_gring_get_dirty_range(&ring, &offset, &size);
	assert(size == 128);
	assert(vrx_gring_allocator_init(&ring, 512));
	assert(vrx_gring_begin(&ring, 2, mapped) && ring.generation != generation);
	free(mapped);
}

int main(void)
{
	test_ring();
	test_ring_threads();
	return 0;
}
