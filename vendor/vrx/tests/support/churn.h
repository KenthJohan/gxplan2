#pragma once
#include "test_gpu.h"
#include "pool.h"
#include <stdlib.h>
#include <string.h>

/* Track the actual object bound and released, independently of registry slots. */
static enum { PRESENT,
	SKIP,
	ACQUIRE_FAILED,
	SWAPCHAIN_FAILED,
	SUBMIT_FAILED } outcome;
static SDL_GPUBuffer *bound;
static unsigned       draws, cancellations;

SDL_GPUCommandBuffer *SDLCALL SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *device)
{
	assert(device && !gpu.mapped);
	return outcome == ACQUIRE_FAILED ? NULL : (SDL_GPUCommandBuffer *)&gpu;
}

bool SDLCALL SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *commands, SDL_Window *window,
SDL_GPUTexture **texture, Uint32 *width, Uint32 *height)
{
	assert(commands && window && !width && !height);
	*texture = outcome == SKIP ? NULL : (SDL_GPUTexture *)&gpu;
	return outcome != SWAPCHAIN_FAILED;
}

bool SDLCALL SDL_CancelGPUCommandBuffer(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	++cancellations;
	return true;
}

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *commands,
const SDL_GPUColorTargetInfo *target, Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	assert(commands && target && count == 1 && !depth);
	return (SDL_GPURenderPass *)&gpu;
}

void SDLCALL SDL_EndGPURenderPass(SDL_GPURenderPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_BindGPUGraphicsPipeline(SDL_GPURenderPass *pass, SDL_GPUGraphicsPipeline *pipeline)
{
	assert(pass && pipeline);
}

void SDLCALL SDL_BindGPUVertexBuffers(SDL_GPURenderPass *pass, Uint32 slot,
const SDL_GPUBufferBinding *bindings, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && bindings->offset == 0);
	bound = bindings->buffer;
}

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *commands, Uint32 slot,
const void *data, Uint32 length)
{
	assert(commands && slot == 0 && data && (length == sizeof(float[16]) || length == sizeof(uint32_t)));
}

void SDLCALL SDL_DrawGPUPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Uint32 first_instance)
{
	assert(pass && bound && count == 3 && instances == 1 && !first && !first_instance);
	++draws;
}

SDL_GPUFence *SDLCALL SDL_SubmitGPUCommandBufferAndAcquireFence(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	return outcome == SUBMIT_FAILED ? NULL : (SDL_GPUFence *)&gpu;
}

static vrx_t2_sdlgpu_t  backend;
static vrx_frame_t      frame;
static vrx_t2cmd_list_t list;

static void finish(void)
{
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
	assert(gpu.created == gpu.released && !gpu.transfers && !gpu.mapped);
}

static bool compile(void)
{
	return vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED);
}

static SDL_GPUBuffer *bound_index;
static unsigned       uploads;

SDL_GPUCopyPass *SDLCALL SDL_BeginGPUCopyPass(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	return (SDL_GPUCopyPass *)&gpu;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *src,
const SDL_GPUBufferRegion *dst, bool cycle)
{
	assert(pass && src->transfer_buffer && dst->buffer && !cycle && !gpu.mapped);
	++uploads;
}

void SDLCALL SDL_BindGPUVertexStorageBuffers(SDL_GPURenderPass *pass, Uint32 slot, SDL_GPUBuffer *const *buffers, Uint32 count)
{
	assert(pass && slot < 2 && *buffers && count == 1);
}

void SDLCALL SDL_BindGPUIndexBuffer(SDL_GPURenderPass *pass, const SDL_GPUBufferBinding *binding, SDL_GPUIndexElementSize size)
{
	assert(pass && !binding->offset && size == SDL_GPU_INDEXELEMENTSIZE_16BIT);
	bound_index = binding->buffer;
}

void SDLCALL SDL_DrawGPUIndexedPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances, Uint32 first, Sint32 offset, Uint32 base)
{
	assert(pass && bound && bound_index && count == 3 && instances == 1 && !first && !offset && !base);
	++draws;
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
		assert(vrx_transforms_alloc(&backend.transforms, n, &matrices));
		memset(matrices.cpu_ptr, j, 64 * n);
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v, 0, 12}, .indices = {i, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3, .vertex_stride = 4},
		.transforms     = matrices.destination,
		.instance_count = 1};
		draw.transforms.byte_size = 64;
		for (unsigned k = 0; k < n; ++k) {
			draw.transforms.byte_offset = matrices.destination.byte_offset + k * 64;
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
			assert(vrx_t2_sdlgpu_submit(&backend, &list));
			assert(draws == n && uploads == 1 && bound == (SDL_GPUBuffer *)pair && bound_index == (SDL_GPUBuffer *)(pair + 1));
			assert(!pair[0].released && !pair[1].released);
			pending[slot] = pair;
			++submitted;
		} else {
			assert(vrx_t2_sdlgpu_cancel(&backend));
			assert(pair[0].released && pair[1].released);
		}
		if (observe)
			observe(j, slot, submit, n, &pool, inline_ns, parallel_ns, N / WORKERS);
	}
	pool_fini(&pool);
	finish();
	assert(gpu.fences == submitted && gpu.waits == submitted);
}
