#pragma once
#include "vrx/vrx_stream.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

typedef struct {
	SDL_GPUBuffer          *vertex_buffer;
	SDL_GPUBuffer          *index_buffer;
	SDL_GPUIndexElementSize index_size;
	uint32_t                index_count;
} vrx_sdlgpu_mesh_t;

typedef struct {
	const SDL_GPUTextureSamplerBinding *fragment_samplers;
	uint32_t                            fragment_sampler_count;
} vrx_sdlgpu_material_t;

typedef struct {
	SDL_GPUDevice                  *device;
	SDL_Window                     *window;
	SDL_GPUGraphicsPipeline *const *pipelines;
	size_t                          pipeline_count;
	const vrx_sdlgpu_material_t    *materials;
	size_t                          material_count;
	const vrx_sdlgpu_mesh_t        *meshes;
	size_t                          mesh_count;
	SDL_FColor                      clear_color;
} vrx_backend_sdlgpu_t;

void vrx_backend_sdlgpu_init(vrx_backend_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window);

// Finalize / cleanup the SDL_gpu backend
void vrx_backend_sdlgpu_fini(vrx_backend_sdlgpu_t *backend);

bool vrx_backend_sdlgpu_execute(vrx_backend_sdlgpu_t *backend, vrx_stream_t *s);
