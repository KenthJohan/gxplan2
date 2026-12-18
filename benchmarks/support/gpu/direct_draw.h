#pragma once
#include <SDL3/SDL_gpu.h>

/* Bind at a slice or address a packed triangle by draw offsets. A pipeline
 * change invalidates every binding, including the two storage views. */
static inline void direct_draw(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *pass,
SDL_GPUBuffer *const buffers[3], SDL_GPUGraphicsPipeline *pipeline,
const SDL_GPUTextureSamplerBinding *material, bool reset, bool vertex, bool index,
unsigned v_offset, unsigned i_offset, unsigned first_index, int32_t first_vertex, uint32_t base, unsigned count)
{
	if (reset)
		SDL_BindGPUGraphicsPipeline(pass, pipeline);
	if (material)
		SDL_BindGPUFragmentSamplers(pass, 0, material, 1);
	if (reset || vertex)
		SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){buffers[0], v_offset}, 1);
	if (reset) {
		SDL_BindGPUVertexStorageBuffers(pass, 0, &buffers[2], 1);
		SDL_BindGPUVertexStorageBuffers(pass, 1, &buffers[2], 1);
	}
	SDL_PushGPUVertexUniformData(cmd, 0, &base, sizeof(base));
	if (reset || index)
		SDL_BindGPUIndexBuffer(pass, &(SDL_GPUBufferBinding){buffers[1], i_offset}, SDL_GPU_INDEXELEMENTSIZE_16BIT);
	SDL_DrawGPUIndexedPrimitives(pass, 3, count, first_index, first_vertex, 0);
}
