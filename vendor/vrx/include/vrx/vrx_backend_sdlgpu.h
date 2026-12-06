#pragma once
#include "vrx/vrx_stream.h"
#include "vrx/vrx_gring.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

#define VRX_MAX_GPU_BUFFERS 4096

typedef struct {
	const SDL_GPUTextureSamplerBinding *fragment_samplers;
	uint32_t                            fragment_sampler_count;
} vrx_sdlgpu_material_t;

typedef struct {
	SDL_GPUBuffer          *buffer;
	uint32_t                size;
	SDL_GPUBufferUsageFlags usage;
	uint8_t                 index_size;
} vrx_sdlgpu_buffer_t;

typedef struct {
	SDL_GPUDevice                  *device;
	SDL_Window                     *window;
	SDL_GPUGraphicsPipeline *const *pipelines;
	size_t                          pipeline_count;
	const vrx_sdlgpu_material_t    *materials;
	size_t                          material_count;
	SDL_FColor                      clear_color;
	vrx_sdlgpu_buffer_t             buffers[VRX_MAX_GPU_BUFFERS];
	vrx_gring_allocator_t           ring;
	SDL_GPUTransferBuffer          *transfers[VRX_FRAMES_IN_FLIGHT];
	SDL_GPUFence                   *fences[VRX_FRAMES_IN_FLIGHT];
	uint32_t                        frame_index;
	bool                            frame_active;
	bool                            submission_failed;
} vrx_backend_sdlgpu_t;

bool vrx_backend_sdlgpu_init(vrx_backend_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame);

bool vrx_backend_sdlgpu_register_buffer(vrx_backend_sdlgpu_t *backend, uint16_t handle, SDL_GPUBuffer *buffer, uint32_t size, SDL_GPUBufferUsageFlags usage, uint8_t index_size);
bool vrx_backend_sdlgpu_begin(vrx_backend_sdlgpu_t *backend);

// Finalize / cleanup the SDL_gpu backend
void vrx_backend_sdlgpu_fini(vrx_backend_sdlgpu_t *backend);

bool vrx_backend_sdlgpu_execute(vrx_backend_sdlgpu_t *backend, vrx_stream_t *s);
