#include "vrx/vrx_backend_sdlgpu.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_key.h"
#include <string.h>
#include <stdalign.h>

bool vrx_backend_sdlgpu_init(vrx_backend_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame)
{
	if (!backend)
		return SDL_SetError("Invalid VRX backend");
	memset(backend, 0, sizeof(*backend));
	if (!device || !window || !vrx_gring_allocator_init(&backend->ring, 0, bytes_per_frame))
		return SDL_SetError("Invalid VRX backend or ring size (must be a nonzero multiple of 256)");
	backend->device              = device;
	backend->window              = window;
	backend->clear_color         = (SDL_FColor){0.05f, 0.06f, 0.09f, 1.0f};
	SDL_GPUBufferCreateInfo info = {
	.usage = SDL_GPU_BUFFERUSAGE_VERTEX,
	.size  = bytes_per_frame * VRX_FRAMES_IN_FLIGHT,
	};
	backend->buffers[0] = (vrx_sdlgpu_buffer_t){SDL_CreateGPUBuffer(device, &info), info.size, info.usage, 0};
	if (!backend->buffers[0].buffer)
		goto fail;
	info.usage          = SDL_GPU_BUFFERUSAGE_INDEX;
	backend->buffers[1] = (vrx_sdlgpu_buffer_t){SDL_CreateGPUBuffer(device, &info), info.size, info.usage, 2};
	if (!backend->buffers[1].buffer)
		goto fail;
	SDL_GPUTransferBufferCreateInfo transfer_info = {
	.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
	.size  = bytes_per_frame,
	};
	for (size_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		backend->transfers[i] = SDL_CreateGPUTransferBuffer(device, &transfer_info);
		if (!backend->transfers[i])
			goto fail;
	}
	return true;
fail:
	vrx_backend_sdlgpu_fini(backend);
	return false;
}

bool vrx_backend_sdlgpu_register_buffer(vrx_backend_sdlgpu_t *backend, uint16_t handle, SDL_GPUBuffer *buffer, uint32_t size, SDL_GPUBufferUsageFlags usage, uint8_t index_size)
{
	if (!backend || !backend->device || handle < 2 || handle >= VRX_MAX_GPU_BUFFERS ||
	    !buffer || !size || !(usage & (SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_INDEX)) ||
	    (usage & (SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_INDEX)) ==
	    (SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_INDEX) ||
	    ((usage & SDL_GPU_BUFFERUSAGE_INDEX) ? (index_size != 2 && index_size != 4) : index_size != 0) ||
	    backend->buffers[handle].buffer)
		return SDL_SetError("Invalid or already registered VRX buffer");
	backend->buffers[handle] = (vrx_sdlgpu_buffer_t){buffer, size, usage, index_size};
	return true;
}

bool vrx_backend_sdlgpu_begin(vrx_backend_sdlgpu_t *backend)
{
	if (!backend || !backend->device || backend->frame_active || backend->submission_failed)
		return SDL_SetError("Invalid VRX frame begin");
	uint32_t slot = backend->frame_index;
	if (backend->fences[slot]) {
		if (!SDL_WaitForGPUFences(backend->device, true, &backend->fences[slot], 1))
			return false;
		SDL_ReleaseGPUFence(backend->device, backend->fences[slot]);
		backend->fences[slot] = NULL;
	}
	void *mapped = SDL_MapGPUTransferBuffer(backend->device, backend->transfers[slot], false);
	if (!mapped)
		return false;
	if (!vrx_gring_begin(&backend->ring, slot, mapped)) {
		SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[slot]);
		return SDL_SetError("Invalid VRX ring state");
	}
	backend->frame_active = true;
	return true;
}

void vrx_backend_sdlgpu_fini(vrx_backend_sdlgpu_t *backend)
{
	if (!backend || !backend->device)
		return;
	if (backend->frame_active)
		SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[backend->frame_index]);
	/* SDL defers destruction of resources referenced by submitted commands. */
	for (size_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		if (backend->fences[i])
			SDL_ReleaseGPUFence(backend->device, backend->fences[i]);
		if (backend->transfers[i])
			SDL_ReleaseGPUTransferBuffer(backend->device, backend->transfers[i]);
	}
	if (backend->buffers[0].buffer)
		SDL_ReleaseGPUBuffer(backend->device, backend->buffers[0].buffer);
	if (backend->buffers[1].buffer)
		SDL_ReleaseGPUBuffer(backend->device, backend->buffers[1].buffer);
	memset(backend, 0, sizeof(*backend));
}

static bool vrx_validate_buffer(const vrx_backend_sdlgpu_t *backend, uint16_t handle, uint32_t offset, uint64_t bytes, SDL_GPUBufferUsageFlags usage)
{
	if (handle >= VRX_MAX_GPU_BUFFERS)
		return false;
	const vrx_sdlgpu_buffer_t *buffer = &backend->buffers[handle];
	if (!buffer->buffer || !(buffer->usage & usage) || offset > buffer->size || bytes > buffer->size - offset)
		return false;
	if (handle == backend->ring.gpu_buffer_handle || handle == backend->ring.gpu_buffer_handle + 1) {
		uint32_t start, size;
		vrx_gring_get_dirty_range(&backend->ring, &start, &size);
		if (offset < start || offset > start + size || bytes > start + size - offset)
			return false;
	}
	return true;
}

static bool vrx_validate_commands(const vrx_backend_sdlgpu_t *backend, const vrx_stream_t *stream)
{
	for (size_t i = 0; i < stream->sorted_count; ++i) {
		vrx_sortentry_t entry    = stream->sorted[i];
		uint32_t        pipeline = VRX_KEY_GET_PIPE(entry.key);
		uint32_t        material = VRX_KEY_GET_MATERIAL(entry.key);
		if (!backend->pipelines || pipeline >= backend->pipeline_count || !backend->pipelines[pipeline] ||
		    !backend->materials || material >= backend->material_count ||
		    (backend->materials[material].fragment_sampler_count && !backend->materials[material].fragment_samplers))
			return SDL_SetError("Invalid VRX pipeline or material");
		switch (entry.tag) {
		case VRX_GCMD_TAG_INDEXED: {
			if (entry.payload_offset % alignof(vrx_gcmd_indexed_t))
				return SDL_SetError("Invalid VRX draw command alignment");
			const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
			if (!cmd->count || !cmd->instance_count ||
			    !vrx_validate_buffer(backend, cmd->vbo_handle, cmd->vertex_byte_offset, 1, SDL_GPU_BUFFERUSAGE_VERTEX))
				return SDL_SetError("Invalid VRX vertex buffer or draw count");
			if (cmd->ibo_handle >= VRX_MAX_GPU_BUFFERS)
				return SDL_SetError("Invalid VRX index buffer, offset, count or index size");
			const vrx_sdlgpu_buffer_t *index_buffer = &backend->buffers[cmd->ibo_handle];
			if ((index_buffer->index_size != 2 && index_buffer->index_size != 4) ||
			    cmd->index_byte_offset % index_buffer->index_size ||
			    !vrx_validate_buffer(backend, cmd->ibo_handle, cmd->index_byte_offset,
			    (uint64_t)cmd->count * index_buffer->index_size, SDL_GPU_BUFFERUSAGE_INDEX))
				return SDL_SetError("Invalid VRX index buffer, offset, count or index size");
			break;
		}
		case VRX_GCMD_TAG_ARRAY: {
			if (entry.payload_offset % alignof(vrx_gcmd_array_t))
				return SDL_SetError("Invalid VRX draw command alignment");
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			if (!cmd->count || !cmd->instance_count ||
			    !vrx_validate_buffer(backend, cmd->vbo_handle, cmd->vertex_byte_offset, 1, SDL_GPU_BUFFERUSAGE_VERTEX))
				return SDL_SetError("Invalid VRX vertex buffer or draw count");
			break;
		}
		default:
			return SDL_SetError("Invalid VRX draw command tag %u", entry.tag);
		}
	}
	return true;
}

static void vrx_bind_draw_vertex(const vrx_backend_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands,
SDL_GPURenderPass *pass, uint16_t handle, uint32_t offset, const float model_matrix[16])
{
	SDL_GPUBufferBinding vertex = {backend->buffers[handle].buffer, offset};
	SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
	SDL_PushGPUVertexUniformData(commands, 0, model_matrix, 16 * sizeof(float));
}

bool vrx_backend_sdlgpu_execute(vrx_backend_sdlgpu_t *backend, vrx_stream_t *stream)
{
	if (!backend || !backend->device || !backend->frame_active || !stream || !stream->buckets)
		return SDL_SetError("Invalid VRX frame or stream");
	vrx_stream_rsort(stream);
	if (!vrx_validate_commands(backend, stream))
		return false;

	uint32_t slot = backend->frame_index;
	uint32_t offset, size;
	vrx_gring_get_dirty_range(&backend->ring, &offset, &size);
	uint32_t padded_size = (size + 3u) & ~3u;
	if (padded_size > size)
		memset(backend->ring.mapped_base + size, 0, padded_size - size);
	size = padded_size;
	SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[slot]);
	backend->ring.mapped_base = NULL;
	backend->frame_active     = false;

	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(backend->device);
	if (!commands)
		return false;
	SDL_GPUTexture *swapchain = NULL;
	if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, backend->window, &swapchain, NULL, NULL)) {
		SDL_CancelGPUCommandBuffer(commands);
		return false;
	}
	bool ok = true;
	if (swapchain && size) {
		SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
		if (!copy) {
			ok = false;
		} else {
			SDL_GPUTransferBufferLocation source = {backend->transfers[slot], 0};
			SDL_GPUBufferRegion           dest   = {backend->buffers[0].buffer, offset, size};
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			dest.buffer = backend->buffers[1].buffer;
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			SDL_EndGPUCopyPass(copy);
		}
	}
	SDL_GPUColorTargetInfo target = {
	.texture     = swapchain,
	.clear_color = backend->clear_color,
	.load_op     = SDL_GPU_LOADOP_CLEAR,
	.store_op    = SDL_GPU_STOREOP_STORE,
	};
	SDL_GPURenderPass *pass = NULL;
	if (swapchain && ok) {
		pass = SDL_BeginGPURenderPass(commands, &target, 1, NULL);
		if (!pass)
			ok = false;
	}
	int active_pass = -1, active_pipeline = -1, active_material = -1;
	for (size_t i = 0; ok && pass && i < stream->sorted_count; ++i) {
		vrx_sortentry_t entry    = stream->sorted[i];
		int             pass_id  = (int)VRX_KEY_GET_PASS(entry.key);
		int             pipeline = (int)VRX_KEY_GET_PIPE(entry.key);
		int             material = (int)VRX_KEY_GET_MATERIAL(entry.key);
		if (active_pass != -1 && active_pass != pass_id) {
			SDL_EndGPURenderPass(pass);
			target.load_op = SDL_GPU_LOADOP_LOAD;
			pass           = SDL_BeginGPURenderPass(commands, &target, 1, NULL);
			if (!pass) {
				ok = false;
				break;
			}
			active_pipeline = active_material = -1;
		}
		active_pass = pass_id;
		if (pipeline != active_pipeline) {
			SDL_BindGPUGraphicsPipeline(pass, backend->pipelines[pipeline]);
			active_pipeline = pipeline;
			active_material = -1;
		}
		if (material != active_material) {
			const vrx_sdlgpu_material_t *binding = &backend->materials[material];
			if (binding->fragment_sampler_count)
				SDL_BindGPUFragmentSamplers(pass, 0, binding->fragment_samplers, binding->fragment_sampler_count);
			active_material = material;
		}
		switch (entry.tag) {
		case VRX_GCMD_TAG_INDEXED: {
			const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
			vrx_bind_draw_vertex(backend, commands, pass, cmd->vbo_handle, cmd->vertex_byte_offset, cmd->model_matrix);
			SDL_GPUBufferBinding index = {backend->buffers[cmd->ibo_handle].buffer, cmd->index_byte_offset};
			SDL_BindGPUIndexBuffer(pass, &index, backend->buffers[cmd->ibo_handle].index_size == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
			SDL_DrawGPUIndexedPrimitives(pass, cmd->count, cmd->instance_count, 0, 0, 0);
			break;
		}
		case VRX_GCMD_TAG_ARRAY: {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			vrx_bind_draw_vertex(backend, commands, pass, cmd->vbo_handle, cmd->vertex_byte_offset, cmd->model_matrix);
			SDL_DrawGPUPrimitives(pass, cmd->count, cmd->instance_count, 0, 0);
			break;
		}
		default:
			ok = SDL_SetError("Invalid VRX draw command tag %u", entry.tag);
			break;
		}
	}
	if (pass)
		SDL_EndGPURenderPass(pass);
	backend->fences[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	if (!backend->fences[slot]) {
		backend->submission_failed = true;
		return false;
	}
	backend->frame_index = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	return ok;
}
