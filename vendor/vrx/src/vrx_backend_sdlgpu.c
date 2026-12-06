#include "vrx/vrx_backend_sdlgpu.h"
#include "vrx/vrx_stream.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_key.h"
#include <stdbool.h>
#include <SDL3/SDL_gpu.h>
#include <string.h>

void vrx_backend_sdlgpu_init(vrx_backend_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window)
{
	memset(backend, 0, sizeof(*backend));
	backend->device      = device;
	backend->window      = window;
	backend->clear_color = (SDL_FColor){0.05f, 0.06f, 0.09f, 1.0f};
}

void vrx_backend_sdlgpu_fini(vrx_backend_sdlgpu_t *backend)
{
	memset(backend, 0, sizeof(*backend));
}

bool vrx_backend_sdlgpu_execute(vrx_backend_sdlgpu_t *backend, vrx_stream_t *stream)
{
	vrx_stream_rsort(stream);

	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(backend->device);
	if (!commands) {
		return false;
	}
	SDL_GPUTexture *swapchain = NULL;
	if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, backend->window, &swapchain, NULL, NULL)) {
		SDL_CancelGPUCommandBuffer(commands);
		return false;
	}
	if (!swapchain) {
		return SDL_SubmitGPUCommandBuffer(commands);
	}

	SDL_GPUColorTargetInfo target = {
	.texture     = swapchain,
	.clear_color = backend->clear_color,
	.load_op     = SDL_GPU_LOADOP_CLEAR,
	.store_op    = SDL_GPU_STOREOP_STORE,
	};
	SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &target, 1, NULL);
	if (!pass) {
		SDL_SubmitGPUCommandBuffer(commands);
		return false;
	}
	int active_pass       = -1;
	int active_pipeline   = -1;
	int active_material   = -1;
	int active_mesh       = -1;
	int active_vbo_offset = -1;
	int active_ibo        = -1;
	int active_ibo_offset = -1;
	int active_vbo        = -1;
	for (size_t i = 0; i < stream->sorted_count; ++i) {
		vrx_sortentry_t entry    = stream->sorted[i];
		int             pass_id  = (int)VRX_KEY_GET_PASS(entry.key);
		int             pipeline = VRX_KEY_GET_PIPE(entry.key);
		int             material = VRX_KEY_GET_MATERIAL(entry.key);
		uint16_t        mesh_id;
		uint32_t        index_count;
		uint32_t        instance_count;
		uint32_t        first_index   = 0;
		int32_t         vertex_offset = 0;
		const void     *vertex_uniform_data;
		size_t          vertex_uniform_size;
		switch (entry.tag) {
		case VRX_GCMD_TAG_INDEXED: {
			const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);

			if (cmd->vbo_handle != active_vbo || cmd->vertex_byte_offset != active_vbo_offset) {
				// TODO: Bind the vertex buffer with the correct offset using SDL_gpu functions.
				active_vbo        = cmd->vbo_handle;
				active_vbo_offset = cmd->vertex_byte_offset;
			}

			if (cmd->ibo_handle != VRX_INVALID_HANDLE) {
				if (cmd->ibo_handle != active_ibo || cmd->index_byte_offset != active_ibo_offset) {
					// TODO: Bind the index buffer with the correct offset using SDL_gpu functions.
					active_ibo        = cmd->ibo_handle;
					active_ibo_offset = cmd->index_byte_offset;
				}
				// TODO: Draw indexed primitives using SDL_gpu functions.
			} else {
				// TODO: Draw instanced primitives without an index buffer using SDL_gpu functions.
			}

			break;
		}
		default:
			return SDL_SetError("Unsupported VRX command tag %u", entry.tag);
		}
		if (active_pass != -1 && active_pass != pass_id) {
			SDL_EndGPURenderPass(pass);
			target.load_op = SDL_GPU_LOADOP_LOAD;
			pass           = SDL_BeginGPURenderPass(commands, &target, 1, NULL);
			if (!pass) {
				SDL_SubmitGPUCommandBuffer(commands);
				return false;
			}
			active_pipeline = active_material = active_mesh = -1;
		}
		active_pass = pass_id;
		if (pipeline != active_pipeline) {
			SDL_BindGPUGraphicsPipeline(pass, backend->pipelines[pipeline]);
			active_pipeline = pipeline;
			active_material = -1;
		}
		if (material != active_material) {
			const vrx_sdlgpu_material_t *binding = &backend->materials[material];
			if (binding->fragment_sampler_count) {
				SDL_BindGPUFragmentSamplers(pass, 0, binding->fragment_samplers, binding->fragment_sampler_count);
			}
			active_material = material;
		}
		SDL_PushGPUVertexUniformData(commands, 0, vertex_uniform_data, vertex_uniform_size);
		SDL_DrawGPUIndexedPrimitives(pass, index_count, instance_count, first_index, vertex_offset, 0);
	}
	SDL_EndGPURenderPass(pass);
	return SDL_SubmitGPUCommandBuffer(commands);
}
