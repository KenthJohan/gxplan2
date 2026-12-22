#pragma once
#include "test_gpu.h"
#include "pool.h"
#include <stdlib.h>
#include <string.h>

#include "submission.h"
static vrx_backend_t    backend;
static vrx_frame_t      frame;
static vrx_t2cmd_list_t list;

static void finish(void)
{
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_backend_fini(&backend));
	assert(gpu.created == gpu.released && !gpu.transfers && !gpu.mapped);
}

static bool compile(void)
{
	return vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED);
}

typedef void (*churn_observer_t)(unsigned generation, unsigned slot, bool submit, unsigned draws, const test_pool_t *pool,
uint64_t inline_ns, uint64_t parallel_ns, size_t packets_per_worker);

static void test_churn(churn_observer_t observe)
{
	enum { N    = 16384,
		WORKERS = 4,
		FRAMES  = 60 };
	test_pool_t pool = {.delay = true, .profile = true};
	pool_init(&pool, WORKERS);
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){80 * N, 256, 256, 80 * N, N + 1});
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){WORKERS, N / WORKERS, N / WORKERS * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_init(&list);
	outcome                                      = PRESENT;
	test_buffer_t *pending[VRX_FRAMES_IN_FLIGHT] = {0};
	unsigned       submitted                     = 0;
	for (unsigned j = 0; j < FRAMES; ++j) {
		unsigned n    = j % 3 == 2 ? 64 : N;
		unsigned slot = submitted % VRX_FRAMES_IN_FLIGHT;
		test_begin(&backend, &frame);
		assert(backend.ring.frame_index == slot);
		for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
			if (pending[i])
				for (unsigned a = 0; a < 2; ++a)
					assert(pending[i][a].released == (i == slot));
		pending[slot]            = NULL;
		test_buffer_t      *pair = &gpu.buffers[gpu.created];
		vrx_buffer_handle_t v    = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
		vrx_buffer_handle_t i    = test_buffer(&backend, VRX_BUFFER_INDEX, 6);
		vrx_gring_slice_t   matrices;
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, n, {1, 64, 64}}, &matrices));
		memset(matrices.cpu_ptr, j, 64 * n);
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v, 0, 12}, .indices = {i, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3, .vertex_stride = 4},
		.instance_owner = matrices.instance_owner,
		.instances      = matrices.destination,
		.instance_count = 1};
		draw.instances.byte_size = 64;
		for (unsigned k = 0; k < n; ++k) {
			draw.instances.byte_offset = matrices.destination.byte_offset + k * 64;
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, k % WORKERS), (vrx_draw_t){.sequence = k}, &draw));
		}
		assert(vrx_buffer_release(backend.resources, v) && vrx_buffer_release(backend.resources, i));
		assert(!vrx_buffer_release(backend.resources, v));
		uint64_t start = SDL_GetTicksNS();
		assert(compile());
		uint64_t inline_ns = SDL_GetTicksNS() - start;
		size_t   bytes = list.head, staging = list.staging_size;
		assert(staging == n * 80 && list.stats.emitted_draws == n);
		uint8_t *copy = malloc(bytes + staging);
		assert(copy);
		memcpy(copy, list.buffer, bytes);
		memcpy(copy + bytes, backend.ring.mapped_base, staging);
		memset((void *)list.buffer, 0xcd, bytes);
		memset(backend.ring.mapped_base + n * 64, 0xcd, n * 16);
		pool.calls = pool.dispatch = pool.join = 0;
		start                                  = SDL_GetTicksNS();
		assert(vrx_frame_compile_parallel(&frame, &list, VRX_COMPILE_OPTIMIZED, &pool.executor));
		uint64_t parallel_ns = SDL_GetTicksNS() - start;
		assert((n == N ? pool.calls >= 3 : pool.calls == 0));
		assert(list.head == bytes && list.staging_size == staging);
		assert(!memcmp(copy, list.buffer, bytes) && !memcmp(copy + bytes, backend.ring.mapped_base, staging));
		free(copy);
		assert(!pair[0].released && !pair[1].released);
		bool submit = j % 5 != 3;
		if (submit) {
			draws = uploads = 0;
			bound = bound_index = NULL;
			assert(vrx_backend_submit(&backend, &list));
			assert(draws == n && uploads == 1 && bound == (SDL_GPUBuffer *)pair && bound_index == (SDL_GPUBuffer *)(pair + 1));
			assert(!pair[0].released && !pair[1].released);
			pending[slot] = pair;
			++submitted;
		} else {
			assert(vrx_backend_cancel(&backend));
			assert(pair[0].released && pair[1].released);
		}
		if (observe)
			observe(j, slot, submit, n, &pool, inline_ns, parallel_ns, N / WORKERS);
	}
	pool_fini(&pool);
	finish();
	assert(gpu.fences == submitted && gpu.waits == submitted);
}
