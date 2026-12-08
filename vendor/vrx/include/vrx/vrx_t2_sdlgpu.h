#pragma once
#include "vrx/vrx_gring.h"
#include "vrx/vrx_t2.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

#define VRX_MAX_GPU_BUFFERS 32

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
	vrx_transforms_t                transforms;
	SDL_GPUTransferBuffer          *transfers[VRX_FRAMES_IN_FLIGHT];
	SDL_GPUFence                   *fences[VRX_FRAMES_IN_FLIGHT];
	uint32_t                        frame_index;
	bool                            frame_active;
	bool                            submission_failed;
} vrx_t2_sdlgpu_t;

bool vrx_t2_sdlgpu_init(vrx_t2_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame);
bool vrx_t2_sdlgpu_register_buffer(vrx_t2_sdlgpu_t *backend, uint16_t handle, SDL_GPUBuffer *buffer, uint32_t size, SDL_GPUBufferUsageFlags usage, uint8_t index_size);
bool vrx_t2_sdlgpu_begin(vrx_t2_sdlgpu_t *backend);
void vrx_t2_sdlgpu_fini(vrx_t2_sdlgpu_t *backend);
/* Validate, upload and submit a compiled frame. The caller retains the list. */
bool vrx_t2_sdlgpu_submit(vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list);

/* Replay a compiled list into an existing command buffer and swapchain texture. */
bool vrx_t2_sdlgpu_execute(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands, SDL_GPUTexture *swapchain, const vrx_t2cmd_list_t *list);
