#include "test_gpu.h"
#include <stdlib.h>
#include <string.h>

test_gpu_t gpu;

SDL_WindowFlags SDLCALL SDL_GetWindowFlags(SDL_Window *window)
{
	assert(window);
	return 0;
}

SDL_GPUTextureFormat SDLCALL SDL_GetGPUSwapchainTextureFormat(SDL_GPUDevice *device, SDL_Window *window)
{
	assert(device && window);
	return SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
}

SDL_GPUShaderFormat SDLCALL SDL_GetGPUShaderFormats(SDL_GPUDevice *device)
{
	assert(device);
	return SDL_GPU_SHADERFORMAT_SPIRV;
}

SDL_GPUBuffer *SDLCALL SDL_CreateGPUBuffer(SDL_GPUDevice *device, const SDL_GPUBufferCreateInfo *info)
{
	assert(device && info->size && gpu.created < SDL_arraysize(gpu.buffers));
	test_buffer_t *buffer = &gpu.buffers[gpu.created++];
	*buffer               = (test_buffer_t){.usage = info->usage, .size = info->size};
	return (SDL_GPUBuffer *)buffer;
}

void SDLCALL SDL_SetGPUBufferName(SDL_GPUDevice *device, SDL_GPUBuffer *buffer, const char *name)
{
	assert(device && buffer && name);
}

void SDLCALL SDL_ReleaseGPUBuffer(SDL_GPUDevice *device, SDL_GPUBuffer *buffer)
{
	assert(device && buffer);
	for (unsigned i = 0; i < gpu.created; ++i) {
		if (buffer == (SDL_GPUBuffer *)&gpu.buffers[i]) {
			assert(!gpu.buffers[i].released);
			gpu.buffers[i].released = true;
			++gpu.released;
			return;
		}
	}
	assert(0 && "VRX released an imported buffer");
}

SDL_GPUTransferBuffer *SDLCALL SDL_CreateGPUTransferBuffer(SDL_GPUDevice *device, const SDL_GPUTransferBufferCreateInfo *info)
{
	assert(device && info->size);
	size_t size  = ((size_t)info->size + 255) & ~(size_t)255;
	void  *bytes = aligned_alloc(256, size);
	assert(bytes);
	memset(bytes, 0, size);
	++gpu.transfers;
	return bytes;
}

void SDLCALL SDL_ReleaseGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer && gpu.transfers);
	--gpu.transfers;
	free(transfer);
}

void *SDLCALL SDL_MapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer, bool cycle)
{
	assert(device && transfer && !cycle && !gpu.mapped);
	gpu.mapped = true;
	return transfer;
}

void SDLCALL SDL_UnmapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer && gpu.mapped);
	gpu.mapped = false;
}

bool SDLCALL SDL_WaitForGPUFences(SDL_GPUDevice *device, bool all, SDL_GPUFence *const *fences, Uint32 count)
{
	assert(device && all && count == 1 && *fences);
	++gpu.waits;
	return !gpu.fail_wait;
}

void SDLCALL SDL_ReleaseGPUFence(SDL_GPUDevice *device, SDL_GPUFence *fence)
{
	assert(device && fence);
	++gpu.fences;
}

bool SDLCALL SDL_WaitForGPUIdle(SDL_GPUDevice *device)
{
	assert(device);
	++gpu.idle;
	return !gpu.fail_idle;
}

void test_backend_init(vrx_backend_t *backend, uint32_t capacity)
{
	vrx_frame_limits_t limits = test_limits(capacity);
	test_backend_init_limits(backend, &limits);
}

void test_backend_init_limits(vrx_backend_t *backend, const vrx_frame_limits_t *limits)
{
	static const vrx_sdlgpu_pipeline_t pipelines[] = {
	[0 ... TEST_ARRAY_PIPELINE - 1] = {(SDL_GPUGraphicsPipeline *)&gpu, {1, 64, 64}},
	[TEST_ARRAY_PIPELINE]           = {.pipeline = (SDL_GPUGraphicsPipeline *)&gpu}};
	static const vrx_sdlgpu_material_t materials[UINT16_MAX + 1u] = {0};
	assert(gpu.created == gpu.released && !gpu.transfers && !gpu.mapped);
	gpu = (test_gpu_t){0};
	assert(vrx_sdlgpu_init(backend, (SDL_GPUDevice *)&gpu, (SDL_Window *)&gpu, limits));
	*vrx_sdlgpu_views(backend) = (vrx_sdlgpu_views_t){pipelines, SDL_arraysize(pipelines), materials, SDL_arraysize(materials), NULL};
}

vrx_buffer_handle_t test_buffer(vrx_backend_t *backend, vrx_buffer_usage_t usage, uint32_t bytes)
{
	vrx_buffer_handle_t buffer;
	vrx_buffer_desc_t   desc = {bytes, usage, VRX_MEMORY_GPU, "test"};
	assert(vrx_buffer_create(backend->resources, &desc, &buffer));
	return buffer;
}

static const vrx_phase_desc_t phase     = {VRX_PHASE_STRICT};
static const vrx_pass_desc_t  pass      = {.phases = &phase, .phase_count = 1};
const vrx_frame_desc_t        test_desc = {&pass, 1};

void test_begin(vrx_backend_t *backend, vrx_frame_t *frame)
{
	assert(vrx_backend_begin(backend));
	assert(vrx_frame_begin(frame, backend->resources, &backend->ring, &test_desc));
}
