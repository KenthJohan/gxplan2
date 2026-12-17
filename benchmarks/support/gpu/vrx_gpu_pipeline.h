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
	SDL_GPUShaderCreateInfo info = {
	.code_size = sizeof(triangle_vert), .code = (const Uint8 *)triangle_vert, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = 2, .num_uniform_buffers = 1};
	SDL_GPUShader *vs = SDL_CreateGPUShader(device, &info);
	CHECK(vs);
	info = (SDL_GPUShaderCreateInfo){
	.code_size = bytes, .code = (const Uint8 *)fragment_code, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT, .num_samplers = samplers};
	SDL_GPUShader *fs = SDL_CreateGPUShader(device, &info);
	CHECK(fs);
	SDL_GPUGraphicsPipeline *p = create_triangle_pipeline(device, window, vs, fs);
	CHECK(p);
	SDL_ReleaseGPUShader(device, fs);
	SDL_ReleaseGPUShader(device, vs);
	return p;
}
