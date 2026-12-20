#pragma once
#include <SDL3/SDL.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"

#include "vertex.h"

typedef struct {
	const uint32_t *code;
	size_t          bytes;
	bool            indexed;
} vertex_shader_t;

static const vertex_shader_t triangle_shader  = {triangle_vert, sizeof(triangle_vert), true};
static const vertex_shader_t particles_shader = {particles_vert, sizeof(particles_vert), false};

static inline SDL_GPUGraphicsPipelineCreateInfo triangle_pipeline_info(const SDL_GPUColorTargetDescription *color, SDL_GPUShader *vertex, SDL_GPUShader *fragment)
{
	static const SDL_GPUVertexBufferDescription vertex_buffer = {
	.slot       = 0,
	.pitch      = sizeof(vertex_t),
	.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
	};
	static const SDL_GPUVertexAttribute attributes[] = {
	{.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = offsetof(vertex_t, position)},
	{.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = offsetof(vertex_t, color)},
	};
	return (SDL_GPUGraphicsPipelineCreateInfo){
	.vertex_shader      = vertex,
	.fragment_shader    = fragment,
	.vertex_input_state = {.vertex_buffer_descriptions = &vertex_buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = 2},
	.primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	.target_info        = {.color_target_descriptions = color, .num_color_targets = 1},
	};
}

static inline SDL_GPUGraphicsPipeline *create_triangle_pipeline(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUShader *vertex, SDL_GPUShader *fragment)
{
	SDL_GPUColorTargetDescription     color = {.format = SDL_GetGPUSwapchainTextureFormat(device, window)};
	SDL_GPUGraphicsPipelineCreateInfo info  = triangle_pipeline_info(&color, vertex, fragment);
	return SDL_CreateGPUGraphicsPipeline(device, &info);
}

static inline SDL_GPUShader *triangle_vertex_shader(SDL_GPUDevice *device, const vertex_shader_t *vertex)
{
	SDL_GPUShaderCreateInfo shader = {
	.code_size           = vertex->bytes,
	.code                = (const Uint8 *)vertex->code,
	.entrypoint          = "main",
	.format              = SDL_GPU_SHADERFORMAT_SPIRV,
	.stage               = SDL_GPU_SHADERSTAGE_VERTEX,
	.num_storage_buffers = vertex->indexed ? 2 : 0,
	.num_uniform_buffers = 1};
	return SDL_CreateGPUShader(device, &shader);
}

static inline SDL_GPUShader *triangle_fragment_shader(SDL_GPUDevice *device, const void *code, size_t size, unsigned samplers)
{
	SDL_GPUShaderCreateInfo shader = {.code_size = size, .code = code, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT, .num_samplers = samplers};
	return SDL_CreateGPUShader(device, &shader);
}

static inline bool create_pipelines(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUGraphicsPipeline **pipelines)
{
	SDL_GPUShader *fragment = triangle_fragment_shader(device, triangle_frag, sizeof(triangle_frag), 0);
	if (!fragment)
		return false;
	const vertex_shader_t *shaders[] = {&triangle_shader, &particles_shader};
	for (unsigned i = 0; i < 2; ++i) {
		SDL_GPUShader *vertex = triangle_vertex_shader(device, shaders[i]);
		if (!vertex)
			break;
		pipelines[i] = create_triangle_pipeline(device, window, vertex, fragment);
		SDL_ReleaseGPUShader(device, vertex);
		if (!pipelines[i])
			break;
		if (i == 1) {
			SDL_ReleaseGPUShader(device, fragment);
			return true;
		}
	}
	SDL_ReleaseGPUShader(device, fragment);
	return false;
}
