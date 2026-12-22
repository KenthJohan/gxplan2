#pragma once
#include "../../support/gpu/direct_draw.h"
#include "../../../vendor/vrx/src/resources/upload.h"

/* Strict grid, three packed dynamic uploads, one instance per draw.
 * Derive native arguments from the producer ranges without reading T2. */
static bool record_sdl(const vrx_backend_t *b, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture)
{
	const vrx_sdlgpu_state_t *native = (const vrx_sdlgpu_state_t *)b->state;
	const vrx_upload_plan_t  *p      = b->ring.uploads;
	SDL_GPUCopyPass          *copy   = SDL_BeginGPUCopyPass(cmd);
	if (!copy)
		return false;
	SDL_GPUBuffer *buffers[3];
	for (unsigned a = 0; a < 3; a++) {
		buffers[a] = vrx_registry_native(b->resources, p->buffers[a]);
		SDL_UploadToGPUBuffer(copy, &(SDL_GPUTransferBufferLocation){native->transfers[b->state->slot], p->requests[a].source_offset},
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
		bool                                reset    = !j || replay_state == PIPELINE_STATE;
		unsigned                            mesh     = unique ? j : 0;
		const SDL_GPUTextureSamplerBinding *material = reset || replay_state == MATERIAL_STATE ?
		                                               native->views.materials[replay_state == MATERIAL_STATE ? (j * 2654435761u) >> 24 : 0].fragment_samplers :
		                                               NULL;
		direct_draw(cmd, pass, buffers, reset ? native->views.pipelines[j % 2].pipeline : NULL, material, reset, vertex, index,
		p->requests[0].destination_offset + (vertex ? 60 * mesh : 0),
		p->requests[1].destination_offset + (index ? 6 * mesh : 0),
		index ? 0 : 3 * mesh, vertex ? 0 : (int32_t)(3 * mesh),
		p->requests[3].destination_offset / 16 + j, 1);
	}
	SDL_EndGPURenderPass(pass);
	return true;
}
