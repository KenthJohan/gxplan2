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
	for (size_t i = 0; i < stream->sorted_count; ++i) {
		vrx_sortentry_t entry    = stream->sorted[i];
		uint16_t        pipeline = VRX_KEY_GET_PIPE(entry.key);
		uint16_t        material = VRX_KEY_GET_MATERIAL(entry.key);
		if (entry.tag != VRX_GCMD_TAG_MESH) {
			return SDL_SetError("Unsupported VRX command tag %u", entry.tag);
		}
		const vrx_gcmd_mesh_t *mesh = vrx_stream_payload(stream, entry);
		if (pipeline >= backend->pipeline_count || !backend->pipelines[pipeline] ||
		    material >= backend->material_count || mesh->mesh_buffer_id >= backend->mesh_count ||
		    !backend->meshes[mesh->mesh_buffer_id].vertex_buffer || !backend->meshes[mesh->mesh_buffer_id].index_buffer) {
			return SDL_SetError("Invalid VRX pipeline, material or mesh ID");
		}
	}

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
	int active_pass     = -1;
	int active_pipeline = -1;
	int active_material = -1;
	int active_mesh     = -1;
	for (size_t i = 0; i < stream->sorted_count; ++i) {
		vrx_sortentry_t        entry    = stream->sorted[i];
		int                    pass_id  = (int)VRX_KEY_GET_PASS(entry.key);
		int                    pipeline = VRX_KEY_GET_PIPE(entry.key);
		int                    material = VRX_KEY_GET_MATERIAL(entry.key);
		const vrx_gcmd_mesh_t *mesh     = vrx_stream_payload(stream, entry);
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
		if (mesh->mesh_buffer_id != active_mesh) {
			const vrx_sdlgpu_mesh_t *buffers = &backend->meshes[mesh->mesh_buffer_id];
			SDL_GPUBufferBinding     vertex  = {.buffer = buffers->vertex_buffer, .offset = 0};
			SDL_GPUBufferBinding     index   = {.buffer = buffers->index_buffer, .offset = 0};
			SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
			SDL_BindGPUIndexBuffer(pass, &index, buffers->index_size);
			active_mesh = mesh->mesh_buffer_id;
		}
		SDL_PushGPUVertexUniformData(commands, 0, mesh->model_matrix, sizeof(mesh->model_matrix));
		SDL_DrawGPUIndexedPrimitives(pass, mesh->index_count, 1, mesh->first_index, mesh->vertex_offset, 0);
	}
	SDL_EndGPURenderPass(pass);
	return SDL_SubmitGPUCommandBuffer(commands);
}
