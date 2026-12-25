/* Time reservation separately from writes without per-allocation clocks.
 * Every policy returns the same 8,192 independently checked requests. */
#include "test_gpu.h"
#include "../../../vendor/vrx/src/resources/upload.h"
#include "../../../vendor/vrx/src/vrx_t2.h"
#include <SDL3/SDL_timer.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

enum { N        = 8192,
	CAP         = 8 * N,
	MAX_THREADS = 8,
	BLOCK       = 128 };
typedef enum { SINGLE,
	LOCAL,
	BULK } policy_t;

typedef struct {
	pthread_barrier_t      barrier;
	vrx_gring_allocator_t *ring;
	vrx_gring_block_t      blocks[N];
	unsigned               bytes, workers, step;
	policy_t               policy;
	bool                   stop;
} pool_t;

typedef struct {
	_Alignas(64) pool_t *pool;
	unsigned id;
	uint64_t ns, retries;
} worker_t;

static void sync_pool(pool_t *p)
{
	int r = pthread_barrier_wait(&p->barrier);
	assert(!r || r == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void *produce(void *arg)
{
	worker_t *w     = arg;
	pool_t   *p     = w->pool;
	unsigned  count = N / p->workers, first = w->id * count;
	sync_pool(p);
	for (;;) {
		sync_pool(p);
		if (p->stop)
			return NULL;
		const vrx_allocation_t array = {VRX_ALLOC_STORAGE, 1, {0, p->bytes, 8}};
		vrx_failed_exchanges         = 0;
		uint64_t start               = SDL_GetTicksNS();
		if (p->policy != BULK) {
			for (unsigned i = first; i < first + count; i += p->step) {
				vrx_gring_block_t *block = p->blocks + i / p->step;
				if (p->policy == SINGLE) {
					assert(vrx_gring_alloc(p->ring, &array, &block->first));
					block->stride = 8;
				} else {
					assert(vrx_gring_alloc_block(p->ring, p->step, &array, block));
				}
			}
		}
		w->ns      = SDL_GetTicksNS() - start;
		w->retries = vrx_failed_exchanges;
		for (unsigned i = first; i < first + count; ++i) {
			vrx_gring_block_t b      = p->blocks[i / p->step];
			uint32_t          offset = (i % p->step) * b.stride;
			uint32_t          value  = b.first.destination.byte_offset / 8 + i % p->step;
			memset((uint8_t *)b.first.cpu_ptr + offset, value, p->bytes);
		}
		sync_pool(p);
	}
}

static void run(unsigned workers, unsigned origin)
{
	vrx_backend_t      backend;
	vrx_frame_t        frame;
	vrx_t2cmd_list_t   list   = {0};
	vrx_frame_limits_t limits = {CAP + origin, 256, 256, CAP, N};
	test_backend_init_limits(&backend, &limits);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 1, 128}));
	pool_t    pool = {.ring = &backend.ring, .workers = workers};
	pthread_t threads[MAX_THREADS];
	worker_t  jobs[MAX_THREADS];
	assert(!pthread_barrier_init(&pool.barrier, NULL, workers + 1));
	for (unsigned i = 0; i < workers; ++i) {
		jobs[i] = (worker_t){.pool = &pool, .id = i};
		assert(!pthread_create(threads + i, NULL, produce, jobs + i));
	}
	sync_pool(&pool);
	/* Alternate policies and payload lengths within each trial. */
	const unsigned steps[] = {1, BLOCK, N};
	const char    *names[] = {"single", "local", "bulk"};
	for (int trial = -1; trial < 101; ++trial) {
		for (unsigned k = 0; k < 6; ++k) {
			pool.policy    = k % 3;
			pool.step      = steps[pool.policy];
			pool.bytes     = k < 3 ? 5 : 8;
			uint64_t start = SDL_GetTicksNS();
			test_begin(&backend, &frame);
			uint64_t reserve = 0;
			if (pool.policy == BULK) {
				uint64_t t = SDL_GetTicksNS();
				assert(vrx_gring_alloc_block(pool.ring, N, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, pool.bytes, 8}}, pool.blocks));
				reserve = SDL_GetTicksNS() - t;
			}
			sync_pool(&pool);
			sync_pool(&pool);
			uint64_t joined = SDL_GetTicksNS();
			assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
			uint64_t end     = SDL_GetTicksNS();
			uint64_t retries = 0;
			for (unsigned i = 0; i < workers; ++i) {
				retries += jobs[i].retries;
				if (pool.policy != BULK && jobs[i].ns > reserve)
					reserve = jobs[i].ns;
			}
			assert(reserve <= joined - start);
			vrx_compile_stats_t *t = &list.stats;
			assert(t->requested_copies == N && t->emitted_copies == 1 && t->useful_bytes == N * pool.bytes && t->transferred_bytes == CAP);
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, list.buffer + sizeof(vrx_t2cmd_op_t), sizeof(cmd));
			assert(cmd.op == VRX_T2OP_UPLOAD_BUFFER && cmd.source_offset == origin && !cmd.destination.byte_offset && cmd.destination.byte_size == CAP);
			uint32_t next = 0;
			assert(vrx_uploads_match(pool.ring, &next, cmd.source_generation, origin, cmd.destination) && next == N);
			/* Verify every independent request, regardless of which worker
			 * won a claim. A merged command alone cannot prove this. */
			bool seen[N] = {0};
			for (unsigned i = 0; i < N; ++i) {
				const vrx_gring_block_t *block   = pool.blocks + i / pool.step;
				unsigned                 request = block->first.request + i % pool.step;
				assert(request < N && !seen[request] && block->stride == 8);
				seen[request]                     = true;
				const vrx_upload_request_t *write = pool.ring->uploads->requests + request;
				assert(write->bytes == pool.bytes && write->destination_offset == request * 8 && write->source_offset == origin + request * 8);
				assert((uint8_t *)block->first.cpu_ptr + i % pool.step * 8 == pool.ring->mapped_base + write->source_offset);
			}
			for (unsigned i = 0; i < CAP; ++i)
				assert(pool.ring->mapped_base[cmd.source_offset + i] == (i % 8 < pool.bytes ? (uint8_t)(i / 8) : 0));
			if (trial >= 0)
				printf("%s,%u,%u,%d,%u,%" PRIu64 ",%u,%zu,%zu,%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
				names[pool.policy], workers, pool.bytes, trial, N / pool.step, retries, N * (8 - pool.bytes), sizeof(vrx_upload_request_t),
				N / pool.step * sizeof(*pool.blocks), limits.staging_bytes - CAP,
				limits.storage_bytes - pool.ring->uploads->used.destination[VRX_FRAME_STORAGE], t->peak_bytes, reserve, joined - start, end - joined, end - start);
			assert(vrx_backend_cancel(&backend));
		}
	}
	pool.stop = true;
	sync_pool(&pool);
	for (unsigned i = 0; i < workers; ++i)
		assert(!pthread_join(threads[i], NULL));
	assert(!pthread_barrier_destroy(&pool.barrier));
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_backend_fini(&backend));
}

int main(int argc, char **argv)
{
	assert(argc == 1 || (argc == 2 && !strcmp(argv[1], "shared")));
	puts("policy,workers,bytes,sample,locks,retries,padding_B,request_B,results_B,unused_staging_B,unused_storage_B,peak_B,reserve_ns,producer_ns,serial_ns,cpu_ns");
	for (unsigned w = 1; w <= MAX_THREADS; w *= 2)
		run(w, argc == 2 ? 0 : 512);
	return 0;
}
