#pragma once
#include "model.h"
#include <vrx/vrx_sdlgpu.h>
#include "pipelines.h"

static inline bool triangle_pipeline(vrx_renderer_t *renderer, SDL_Window *window, const vertex_shader_t *shader, const void *code, size_t size, unsigned samplers, vrx_pipeline_handle_t *out)
{
	SDL_GPUDevice *device = vrx_sdlgpu_device(renderer);
	SDL_GPUShader *vertex = triangle_vertex_shader(device, shader);
	if (!vertex)
		return false;
	SDL_GPUShader *fragment = triangle_fragment_shader(device, code, size, samplers);
	bool           ok       = false;
	if (fragment) {
		SDL_GPUColorTargetDescription     color = {.format = SDL_GetGPUSwapchainTextureFormat(device, window)};
		SDL_GPUGraphicsPipelineCreateInfo info  = triangle_pipeline_info(&color, vertex, fragment);
		ok                                      = vrx_sdlgpu_pipeline(renderer, &info, shader->indexed ? model_layout : (vrx_layout_t){0}, out);
		SDL_ReleaseGPUShader(device, fragment);
	}
	SDL_ReleaseGPUShader(device, vertex);
	return ok;
}

static inline bool triangle_mesh(vrx_renderer_t *renderer, vrx_geometry_t *out)
{
	const vertex_t vertices[] = {
	{{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}},
	{{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}},
	{{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}},
	};
	const uint16_t indices[] = {0, 1, 2};

	*out = (vrx_geometry_t){.vertices.byte_size = sizeof(vertices), .indices.byte_size = sizeof(indices), .vertex_stride = sizeof(vertex_t), .index_format = VRX_INDEX_U16, .count = 3};
	return vrx_renderer_buffer(renderer, &(vrx_buffer_desc_t){sizeof(vertices), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "Triangle vertices"}, vertices, &out->vertices.buffer) &&
	       vrx_renderer_buffer(renderer, &(vrx_buffer_desc_t){sizeof(indices), VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "Triangle indices"}, indices, &out->indices.buffer);
}
