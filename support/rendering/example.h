#pragma once
#include "triangle.h"
#include <vrx/vrx_vulkan.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	bool vulkan;
	int  frames;
} example_options_t;

static inline bool example_options(int argc, char **argv, example_options_t *options)
{
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--vulkan"))
			options->vulkan = true;
		else if (!strcmp(argv[i], "--frames") && i + 1 < argc) {
			char *end;
			long  frames = strtol(argv[++i], &end, 10);
			if (*end || frames <= 0 || frames > INT_MAX)
				return SDL_SetError("Expected a positive frame count");
			options->frames = (int)frames;
		} else
			return SDL_SetError("Usage: %s [--vulkan] [--frames N]", argv[0]);
	}
	return true;
}

static inline vrx_renderer_t *example_renderer(SDL_Window *window, bool vulkan)
{
	if (vulkan)
		return vrx_vulkan_create(&(vrx_vulkan_desc_t){.window = window});
	return vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .debug = true});
}

static inline bool example_pipeline(vrx_renderer_t *r, SDL_Window *window, bool vulkan, bool particles, vrx_pipeline_handle_t *out)
{
	if (!vulkan)
		return triangle_pipeline(r, window, particles, triangle_frag, sizeof(triangle_frag), 0, out);
	const VkVertexInputAttributeDescription attributes[] = {
	{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vertex_t, position)},
	{1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vertex_t, color)}};
	return vrx_vulkan_pipeline(r, &(vrx_vulkan_pipeline_desc_t){.vertex = particles ? particles_vert : triangle_vert, .vertex_bytes = particles ? sizeof(particles_vert) : sizeof(triangle_vert), .fragment = triangle_frag, .fragment_bytes = sizeof(triangle_frag), .indexed = !particles, .attributes = attributes, .attribute_count = 2, .stride = sizeof(vertex_t)}, out);
}

static inline bool example_material(vrx_renderer_t *r, bool vulkan, vrx_material_handle_t *out)
{
	if (vulkan)
		return vrx_vulkan_material(r, &(vrx_vulkan_material_t){0}, out);
	return vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){0}, out);
}
