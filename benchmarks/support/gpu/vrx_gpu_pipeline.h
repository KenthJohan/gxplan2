#pragma once
#include "../../../support/rendering/pipelines.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr)                                                                                \
	do {                                                                                           \
		if (!(expr)) {                                                                             \
			fprintf(stderr, "%s:%d: %s failed (%s)\n", __FILE__, __LINE__, #expr, SDL_GetError()); \
			exit(1);                                                                               \
		}                                                                                          \
	} while (0)

static inline SDL_GPUGraphicsPipeline *grid_pipeline(SDL_GPUDevice *device, SDL_Window *window, const uint32_t *fragment_code, size_t bytes, unsigned samplers)
{
	SDL_GPUShader *vs = triangle_vertex_shader(device, &triangle_shader);
	CHECK(vs);
	SDL_GPUShader *fs = triangle_fragment_shader(device, fragment_code, bytes, samplers);
	CHECK(fs);
	SDL_GPUGraphicsPipeline *p = create_triangle_pipeline(device, window, vs, fs);
	CHECK(p);
	SDL_ReleaseGPUShader(device, fs);
	SDL_ReleaseGPUShader(device, vs);
	return p;
}
