/* Independent producer kernels. No matrix fill, compiler or per-draw clocks.
 * Keep the raw write floor in test-owned storage, outside the encoder. */
#include "test_gpu.h"
#include "../../../vendor/vrx/src/recording/packet.h"
#include "../../../vendor/vrx/src/resources/registry.h"
#include <SDL3/SDL_timer.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N        = 100000,
	MAX_WORKERS = 8,
	SAMPLES     = 101 };
typedef enum { WRITE,
	FRAME,
	STATIC,
	ENCODE,
	CASES } kernel_t;
static const char *names[] = {"writes", "frame_handles", "static_pins", "encoder"};
typedef struct {
	vrx_packet_t         header;
	vrx_indexed_packet_t payload;
} indexed_t;
_Static_assert(sizeof(indexed_t) == 80, "packet stride");
typedef struct {
	pthread_barrier_t  barrier;
	vrx_resources_t   *resources;
	vrx_gcmd_indexed_t draws[CASES];
	unsigned           workers;
	kernel_t           kernel;
} pool_t;
typedef struct {
	pool_t       *pool;
	unsigned      id;
	vrx_encoder_t encoder;
	indexed_t    *packets;
	uint64_t      duration;
} job_t;

static void sync_workers(pool_t *p)
{
	int result = pthread_barrier_wait(&p->barrier);
	assert(result == 0 || result == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void *worker(void *arg)
{
	job_t  *job = arg;
	pool_t *p   = job->pool;
	sync_workers(p);
	for (;;) {
		sync_workers(p);
		kernel_t kernel = p->kernel;
		if (kernel == CASES)
			return NULL;
		vrx_gcmd_indexed_t draw  = p->draws[kernel];
		uint32_t           n     = N / p->workers;
		uint64_t           start = SDL_GetTicksNS();
		switch (kernel) {
		case WRITE:
			for (uint32_t i = 0; i < n; ++i) {
				uint32_t id     = N - 1 - job->id - i * p->workers;
				job->packets[i] = (indexed_t){{.sequence = id, .tag = VRX_INDEXED}, {draw.geometry, id * 64, 64, 1, draw.instance_owner, draw.flags}};
			}
			break;
		case FRAME:
		case STATIC:
			for (uint32_t i = 0; i < n; ++i)
				assert(vrx_registry_pin(p->resources, job->encoder.generation, &draw.geometry, &draw.instances));
			break;
		case ENCODE:
			for (uint32_t i = 0; i < n; ++i) {
				uint32_t id                = N - 1 - job->id - i * p->workers;
				draw.instances.byte_offset = id * 64;
				assert(vrx_encoder_indexed(job->encoder, (vrx_draw_t){.sequence = id}, &draw));
			}
			break;
		case CASES:
			abort();
		}
		job->duration = SDL_GetTicksNS() - start;
		sync_workers(p);
	}
}

static void measure(unsigned workers)
{
	vrx_frame_t        frame;
	vrx_backend_t      backend;
	vrx_t2cmd_list_t   list   = {0};
	vrx_frame_limits_t limits = {N * 80 + 512, 256, 256, N * 80, 4};
	test_backend_init_limits(&backend, &limits);
	uint32_t n = N / workers;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){workers, n, n * 64}));
	pool_t         pool     = {.workers = workers, .resources = backend.resources};
	vrx_geometry_t geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 60), 0, 60},
	.indices                             = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6},
	.vertex_stride                       = 20,
	.index_format                        = VRX_INDEX_U16,
	.count                               = 3};
	pthread_t      threads[MAX_WORKERS];
	job_t          jobs[MAX_WORKERS];
	assert(!pthread_barrier_init(&pool.barrier, NULL, workers + 1));
	for (unsigned w = 0; w < workers; w++) {
		jobs[w] = (job_t){.pool = &pool, .id = w, .packets = malloc(n * sizeof(indexed_t))};
		assert(jobs[w].packets);
		assert(!pthread_create(&threads[w], NULL, worker, &jobs[w]));
	}
	sync_workers(&pool);
	for (int trial = -1; trial < SAMPLES; ++trial) {
		for (int j = 0; j < CASES; j++) {
			kernel_t k = (trial + 1 + j) % CASES;
			test_begin(&backend, &frame);
			vrx_gring_slice_t v, i, m;
			assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 60, 4}}, &v));
			assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 2}}, &i));
			assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, N, {1, 64, 64}}, &m));
			memset(v.cpu_ptr, 0, 60);
			memset(i.cpu_ptr, 0, 6);
			memset(m.cpu_ptr, 0, N * 64);
			pool.kernel   = k;
			pool.draws[k] = (vrx_gcmd_indexed_t){.geometry = geometry, .instance_owner = m.instance_owner, .instances = {m.destination.buffer, 0, 64}, .instance_count = 1, .flags = VRX_GCMD_INDEXED_BATCHABLE};
			if (k == FRAME) {
				pool.draws[k].geometry.vertices = v.destination;
				pool.draws[k].geometry.indices  = i.destination;
			}
			for (unsigned w = 0; w < workers; w++)
				jobs[w].encoder = vrx_frame_encoder(&frame, w);
			uint64_t start = SDL_GetTicksNS();
			sync_workers(&pool);
			sync_workers(&pool);
			uint64_t total = SDL_GetTicksNS() - start, longest = 0;
			for (unsigned w = 0; w < workers; w++)
				if (jobs[w].duration > longest)
					longest = jobs[w].duration;
			assert(total >= longest);
			vrx_snapshot_t snapshot;
			vrx_registry_resolve(pool.resources, &snapshot);
			assert(vrx_registry_geometry(&snapshot, &geometry, true) == (k == STATIC || k == ENCODE));
			if (k == WRITE || k == ENCODE) {
				for (unsigned w = 0; w < workers; w++) {
					const uint8_t *base = k == WRITE ? (const uint8_t *)jobs[w].packets : jobs[w].encoder.worker->arena;
					for (uint32_t a = 0; a < n; a++) {
						indexed_t packet;
						memcpy(&packet, base + a * sizeof(packet), sizeof(packet));
						uint32_t id = N - 1 - w - a * workers;
						assert(packet.header.sequence == id && packet.header.tag == VRX_INDEXED);
						assert(packet.payload.instance_offset == id * 64 && packet.payload.instance_bytes == 64);
						assert(packet.payload.geometry.vertices.buffer.id == geometry.vertices.buffer.id && packet.payload.geometry.indices.buffer.id == geometry.indices.buffer.id);
						assert(packet.payload.instance_count == 1 && packet.payload.flags == VRX_GCMD_INDEXED_BATCHABLE);
					}
				}
			}
			if (k == ENCODE) {
				assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
				assert(list.stats.emitted_draws == 1 && list.stats.instances == N && !list.stats.compile_ns);
				const uint8_t *src = backend.ring.mapped_base + backend.ring.uploads->requests[3].source_offset;
				for (uint32_t a = 0; a < N; a++) {
					uint32_t index;
					memcpy(&index, src + 16 * a, sizeof(index));
					assert(index == a);
				}
			}
			assert(vrx_backend_cancel(&backend));
			if (trial >= 0)
				printf("%s,%u,%d,%u,%" PRIu64 ",%" PRIu64 "\n", names[k], workers, trial, N, longest, total);
		}
	}
	pool.kernel = CASES;
	sync_workers(&pool);
	for (unsigned w = 0; w < workers; w++) {
		assert(!pthread_join(threads[w], NULL));
		free(jobs[w].packets);
	}
	assert(!pthread_barrier_destroy(&pool.barrier));
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}
int main(void)
{
	puts("kernel,workers,sample,input,record_ns,dispatch_ns");
	for (unsigned w = 1; w <= MAX_WORKERS; w *= 2)
		measure(w);
	return 0;
}
