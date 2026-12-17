#pragma once
#include "../../../vendor/vrx/src/resources/upload.h"

/* Strict grid, three packed dynamic uploads, one instance per draw.
 * Derive native arguments from the producer ranges without reading T2. */
static bool record_sdl(const vrx_t2_sdlgpu_t *b, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture)
{
	const vrx_upload_plan_t *p    = b->ring.uploads;
	SDL_GPUCopyPass         *copy = SDL_BeginGPUCopyPass(cmd);
	if (!copy)
		return false;
	SDL_GPUBuffer *buffers[3];
	for (unsigned a = 0; a < 3; a++) {
		buffers[a] = vrx_registry_native(b->resources, p->buffers[a]);
		SDL_UploadToGPUBuffer(copy, &(SDL_GPUTransferBufferLocation){b->state->transfers[b->state->slot], p->requests[a].source_offset},
		&(SDL_GPUBufferRegion){buffers[a], p->requests[a].destination_offset, p->used.destination[a]}, false);
	}
	SDL_EndGPUCopyPass(copy);
	SDL_GPUColorTargetInfo target = {.texture = texture, .clear_color = {0, 0, 0, 1}, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE};
	SDL_GPURenderPass     *pass   = SDL_BeginGPURenderPass(cmd, &target, 1, NULL);
	if (!pass)
		return false;
	unsigned   n      = p->producers.destination[2] / 64;
	const bool vertex = replay_state == GEOMETRY_STATE || replay_state == VERTEX_ONLY;
	const bool index  = replay_state == GEOMETRY_STATE || replay_state == INDEX_ONLY;
	const bool unique = vertex || index || replay_state == NEITHER;
	for (unsigned j = 0; j < n; j++) {
		bool     reset = !j || replay_state == PIPELINE_STATE;
		unsigned mesh  = unique ? j : 0;
		if (reset)
			SDL_BindGPUGraphicsPipeline(pass, b->pipelines[j % 2]);
		if (reset || replay_state == MATERIAL_STATE)
			SDL_BindGPUFragmentSamplers(pass, 0, b->materials[replay_state == MATERIAL_STATE ? (j * 2654435761u) >> 24 : 0].fragment_samplers, 1);
		if (reset || vertex)
			SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){buffers[0], p->requests[0].destination_offset + 60 * mesh}, 1);
		if (reset) {
			SDL_BindGPUVertexStorageBuffers(pass, 0, &buffers[2], 1);
			SDL_BindGPUVertexStorageBuffers(pass, 1, &buffers[2], 1);
		}
		uint32_t base = p->requests[3].destination_offset / 16 + j;
		SDL_PushGPUVertexUniformData(cmd, 0, &base, sizeof(base));
		if (reset || index)
			SDL_BindGPUIndexBuffer(pass, &(SDL_GPUBufferBinding){buffers[1], p->requests[1].destination_offset + 6 * mesh}, SDL_GPU_INDEXELEMENTSIZE_16BIT);
		SDL_DrawGPUIndexedPrimitives(pass, 3, 1, index ? 0 : 3 * mesh, vertex ? 0 : (int32_t)(3 * mesh), 0);
	}
	SDL_EndGPURenderPass(pass);
	return true;
}
