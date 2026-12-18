#pragma once
#include "test_gpu.h"
/* Track the actual object bound and released, independently of registry slots. */
static enum { PRESENT,
	SKIP,
	ACQUIRE_FAILED,
	SWAPCHAIN_FAILED,
	SUBMIT_FAILED } outcome;
static SDL_GPUBuffer           *bound;
static SDL_GPUGraphicsPipeline *bound_pipeline;
static unsigned                 draws, cancellations;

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
	bound_pipeline = pipeline;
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

static SDL_GPUBuffer *bound_index;
static unsigned       uploads;
static unsigned char  upload_word[8];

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
	if (dst->size == 8)
		SDL_memcpy(upload_word, (char *)src->transfer_buffer + src->offset, 8);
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
