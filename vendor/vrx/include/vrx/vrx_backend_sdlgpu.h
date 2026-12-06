#pragma once
#include "vrx/vrx_stream.h"
#include <SDL3/SDL_gpu.h>

// Opaque type for the SDL_gpu backend
typedef struct {
	SDL_GPUDevice *device;
} vrx_backend_sdlgpu_t;

void vrx_backend_sdlgpu_init(vrx_backend_sdlgpu_t *backend);

// Finalize / cleanup the SDL_gpu backend
void vrx_backend_sdlgpu_fini(vrx_backend_sdlgpu_t *backend);

void vrx_backend_sdlgpu_execute(vrx_backend_sdlgpu_t *backend, vrx_stream_t *s);
