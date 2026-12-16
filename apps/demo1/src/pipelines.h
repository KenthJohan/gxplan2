#pragma once
#include <SDL3/SDL.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

static SDL_GPUGraphicsPipeline *create_triangle_pipeline(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUShader *vertex, SDL_GPUShader *fragment)
{
	SDL_GPUVertexBufferDescription vertex_buffer = {
	.slot       = 0,
	.pitch      = sizeof(vertex_t),
	.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
	};
	SDL_GPUVertexAttribute attributes[] = {
	{.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = offsetof(vertex_t, position)},
	{.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = offsetof(vertex_t, color)},
	};
	SDL_GPUColorTargetDescription     color = {.format = SDL_GetGPUSwapchainTextureFormat(device, window)};
	SDL_GPUGraphicsPipelineCreateInfo info  = {
	 .vertex_shader      = vertex,
	 .fragment_shader    = fragment,
	 .vertex_input_state = {.vertex_buffer_descriptions = &vertex_buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = 2},
	 .primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	 .target_info        = {.color_target_descriptions = &color, .num_color_targets = 1},
    };
	return SDL_CreateGPUGraphicsPipeline(device, &info);
}

static inline bool create_pipelines(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUGraphicsPipeline **pipelines)
{
	SDL_GPUShader          *vertex = NULL, *particles = NULL, *fragment = NULL;
	bool                    result = false;
	SDL_GPUShaderCreateInfo shader = {
	.code_size           = sizeof(triangle_vert),
	.code                = (const Uint8 *)triangle_vert,
	.entrypoint          = "main",
	.format              = SDL_GPU_SHADERFORMAT_SPIRV,
	.stage               = SDL_GPU_SHADERSTAGE_VERTEX,
	.num_storage_buffers = 2,
	.num_uniform_buffers = 1,
	};
	vertex = SDL_CreateGPUShader(device, &shader);
	if (!vertex)
		goto cleanup;
	shader.code_size           = sizeof(particles_vert);
	shader.code                = (const Uint8 *)particles_vert;
	shader.num_storage_buffers = 0;
	particles                  = SDL_CreateGPUShader(device, &shader);
	if (!particles)
		goto cleanup;
	shader.code_size           = sizeof(triangle_frag);
	shader.code                = (const Uint8 *)triangle_frag;
	shader.stage               = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader.num_uniform_buffers = 0;
	fragment                   = SDL_CreateGPUShader(device, &shader);
	if (!fragment)
		goto cleanup;
	pipelines[0] = create_triangle_pipeline(device, window, vertex, fragment);
	if (!pipelines[0])
		goto cleanup;
	pipelines[1] = create_triangle_pipeline(device, window, particles, fragment);
	result       = pipelines[1] != NULL;
cleanup:
	if (vertex)
		SDL_ReleaseGPUShader(device, vertex);
	if (particles)
		SDL_ReleaseGPUShader(device, particles);
	if (fragment)
		SDL_ReleaseGPUShader(device, fragment);
	return result;
}
