#include "vrx/vrx_backend_sdlgpu.h"
#include "vrx/vrx_stream.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_key.h"
#include <stdbool.h>
#include <SDL3/SDL_gpu.h>



void vrx_backend_sdlgpu_init(vrx_backend_sdlgpu_t *backend)
{
	// Initialize SDL_gpu specific context or state here
}

void vrx_backend_sdlgpu_fini(vrx_backend_sdlgpu_t *backend)
{
}

void vrx_backend_sdlgpu_execute(vrx_backend_sdlgpu_t *backend, vrx_stream_t *s)
{
	// 1. Ask the generic stream to merge & sort the 16-byte keys
	vrx_stream_rsort(s);

	// 2. Local stack variables for Tier 2 state tracking (kept in CPU registers!)
	uint8_t  active_pass     = 0xFF;
	uint16_t active_pipeline = 0xFFFF;
	uint16_t active_material = 0xFFFF;
	uint16_t active_vbo      = 0xFFFF;
	bool     in_pass         = false;

	// 3. Plain linear walk over sorted commands
	for (size_t i = 0; i < s->sorted_count; ++i) {
		vrx_sortentry_t e = s->sorted[i];

		// Scope / RenderPass transition
		uint8_t pass_id = VRX_KEY_GET_PASS(e.key);
		if (pass_id != active_pass) {
			if (in_pass) {
                // TODO: End the current render pass
			}
			// TODO: Begin the new render pass
			active_pass     = pass_id;
			in_pass         = true;
			active_pipeline = 0xFFFF;
			active_material = 0xFFFF;
			active_vbo      = 0xFFFF;
		}

		// State deduplication
		uint16_t pipeline = VRX_KEY_GET_PIPE(e.key);
		uint16_t material = VRX_KEY_GET_MATERIAL(e.key);

		if (pipeline != active_pipeline) {
			// TODO: Bind the pipeline
			active_pipeline = pipeline;
		}

		if (material != active_material) {
			// TODO: Bind the material
			active_material = material;
		}

		// Direct typed dispatch
		const void *payload = vrx_stream_payload(s, e);
		switch (e.tag) {
		case VRX_GCMD_TAG_MESH: {
			const vrx_gcmd_mesh_t *cmd = (const vrx_gcmd_mesh_t *)payload;
			if (cmd->mesh_buffer_id != active_vbo) {
				// TODO: Bind the vertex buffer
				active_vbo = cmd->mesh_buffer_id;
			}
			// TODO: Push uniforms
			// TODO: Draw indexed
			break;
		}
		}
	}

	if (in_pass) {
        // TODO: End render pass if we are still in one
	}
}
