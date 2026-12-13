#pragma once

#include "vrx/vrx_sdlgpu.h"

void vrx_sdlgpu_resources_fence_completed(vrx_sdlgpu_t *backend, uint32_t slot);
void vrx_sdlgpu_resources_fini(vrx_sdlgpu_t *backend);
bool vrx_sdlgpu_buffer_resolve(vrx_sdlgpu_t *backend, vrx_buffer_handle_t handle,
    SDL_GPUBuffer **buffer, vrx_buffer_desc_t *desc);
bool vrx_sdlgpu_texture_resolve(vrx_sdlgpu_t *backend, vrx_texture_handle_t handle,
    SDL_GPUTexture **texture, vrx_texture_desc_t *desc);
bool vrx_sdlgpu_swapchain_resolve(vrx_sdlgpu_t *backend, vrx_swapchain_handle_t handle,
    SDL_Window **window);
