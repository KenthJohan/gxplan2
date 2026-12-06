#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_key.h"
#include "vrx/vrx_t2_sdlgpu.h"
#include <string.h>
#include <stdalign.h>

bool vrx_t2_sdlgpu_init(vrx_t2_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame)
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
	vrx_t2_sdlgpu_fini(backend);
	return false;
}

bool vrx_t2_sdlgpu_register_buffer(vrx_t2_sdlgpu_t *backend, uint16_t handle, SDL_GPUBuffer *buffer, uint32_t size, SDL_GPUBufferUsageFlags usage, uint8_t index_size)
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

bool vrx_t2_sdlgpu_begin(vrx_t2_sdlgpu_t *backend)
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

void vrx_t2_sdlgpu_fini(vrx_t2_sdlgpu_t *backend)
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

static bool vrx_validate_buffer(const vrx_t2_sdlgpu_t *backend, uint16_t handle, uint32_t offset, uint64_t bytes, SDL_GPUBufferUsageFlags usage)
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

static bool vrx_validate_commands(const vrx_t2_sdlgpu_t *backend, const vrx_stream_t *stream)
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

bool vrx_t2_sdlgpu_submit(vrx_t2_sdlgpu_t *backend, vrx_stream_t *stream)
{
	if (!backend || !backend->device || !backend->frame_active || !stream || !stream->buckets)
		return SDL_SetError("Invalid VRX frame or stream");
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	if (!vrx_t2cmd_compile(&list, stream)) {
		vrx_t2cmd_list_free(&list);
		return SDL_SetError("Invalid VRX draw command or Tier 2 compilation failed");
	}
	if (!vrx_validate_commands(backend, stream)) {
		vrx_t2cmd_list_free(&list);
		return false;
	}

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
	if (!commands) {
		vrx_t2cmd_list_free(&list);
		return false;
	}
	SDL_GPUTexture *swapchain = NULL;
	if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, backend->window, &swapchain, NULL, NULL)) {
		SDL_CancelGPUCommandBuffer(commands);
		vrx_t2cmd_list_free(&list);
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
	if (swapchain && ok)
		ok = vrx_t2_sdlgpu_execute(backend, commands, swapchain, &list);
	vrx_t2cmd_list_free(&list);
	backend->fences[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	if (!backend->fences[slot]) {
		backend->submission_failed = true;
		return false;
	}
	backend->frame_index = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	return ok;
}

bool vrx_t2_sdlgpu_execute(const vrx_t2_sdlgpu_t *backend,
SDL_GPUCommandBuffer *commands, SDL_GPUTexture *swapchain,
const vrx_t2cmd_list_t *list)
{
	if (!backend || !commands || !swapchain || !list ||
	    list->head > list->capacity || (list->head && !list->buffer))
		return SDL_SetError("Invalid VRX Tier 2 replay arguments");
	SDL_GPUColorTargetInfo target = {
	.texture     = swapchain,
	.clear_color = backend->clear_color,
	.load_op     = SDL_GPU_LOADOP_CLEAR,
	.store_op    = SDL_GPU_STOREOP_STORE,
	};
	SDL_GPURenderPass *pass   = NULL;
	size_t             cursor = 0;
	while (cursor < list->head) {
		vrx_t2cmd_op_t op;
		if (list->head - cursor < sizeof(op))
			goto invalid;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		size_t size;
		switch (op.op) {
		case VRX_T2OP_BEGIN_RENDER_PASS:
		case VRX_T2OP_END_RENDER_PASS:
			size = sizeof(vrx_t2cmd_op_t);
			break;
		case VRX_T2OP_BIND_PIPELINE:
		case VRX_T2OP_BIND_MATERIAL:
			size = sizeof(vrx_t2cmd_bind_handle_t);
			break;
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER:
			size = sizeof(vrx_t2cmd_bind_buffer_t);
			break;
		case VRX_T2OP_PUSH_MODEL_MATRIX:
			size = sizeof(vrx_t2cmd_model_matrix_t);
			break;
		case VRX_T2OP_DRAW_INDEXED:
		case VRX_T2OP_DRAW_ARRAY:
			size = sizeof(vrx_t2cmd_draw_t);
			break;
		default:
			goto invalid;
		}
		if (size > list->head - cursor)
			goto invalid;
		const uint8_t *data = list->buffer + cursor;
		cursor += size;
		if (op.op == VRX_T2OP_BEGIN_RENDER_PASS) {
			if (pass)
				goto invalid;
			pass = SDL_BeginGPURenderPass(commands, &target, 1, NULL);
			if (!pass)
				return false;
			target.load_op = SDL_GPU_LOADOP_LOAD;
		} else if (op.op == VRX_T2OP_END_RENDER_PASS) {
			if (!pass)
				goto invalid;
			SDL_EndGPURenderPass(pass);
			pass = NULL;
		} else if (!pass) {
			goto invalid;
		} else if (op.op == VRX_T2OP_BIND_PIPELINE || op.op == VRX_T2OP_BIND_MATERIAL) {
			vrx_t2cmd_bind_handle_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (op.op == VRX_T2OP_BIND_PIPELINE) {
				if (cmd.handle >= backend->pipeline_count || !backend->pipelines || !backend->pipelines[cmd.handle])
					goto invalid;
				SDL_BindGPUGraphicsPipeline(pass, backend->pipelines[cmd.handle]);
			} else {
				if (cmd.handle >= backend->material_count || !backend->materials)
					goto invalid;
				const vrx_sdlgpu_material_t *material = &backend->materials[cmd.handle];
				if (material->fragment_sampler_count && !material->fragment_samplers)
					goto invalid;
				if (material->fragment_sampler_count)
					SDL_BindGPUFragmentSamplers(pass, 0, material->fragment_samplers, material->fragment_sampler_count);
			}
		} else if (op.op == VRX_T2OP_BIND_VERTEX_BUFFER || op.op == VRX_T2OP_BIND_INDEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (cmd.handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[cmd.handle].buffer)
				goto invalid;
			const vrx_sdlgpu_buffer_t *buffer = &backend->buffers[cmd.handle];
			if (cmd.byte_offset >= buffer->size ||
			    (op.op == VRX_T2OP_BIND_VERTEX_BUFFER && !(buffer->usage & SDL_GPU_BUFFERUSAGE_VERTEX)) ||
			    (op.op == VRX_T2OP_BIND_INDEX_BUFFER &&
			     (!(buffer->usage & SDL_GPU_BUFFERUSAGE_INDEX) ||
			      (buffer->index_size != 2 && buffer->index_size != 4) ||
			      cmd.byte_offset % buffer->index_size)))
				goto invalid;
			SDL_GPUBufferBinding binding = {buffer->buffer, cmd.byte_offset};
			if (op.op == VRX_T2OP_BIND_VERTEX_BUFFER)
				SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
			else
				SDL_BindGPUIndexBuffer(pass, &binding, buffer->index_size == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
		} else if (op.op == VRX_T2OP_PUSH_MODEL_MATRIX) {
			vrx_t2cmd_model_matrix_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			SDL_PushGPUVertexUniformData(commands, 0, cmd.matrix, sizeof(cmd.matrix));
		} else {
			vrx_t2cmd_draw_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (op.op == VRX_T2OP_DRAW_INDEXED)
				SDL_DrawGPUIndexedPrimitives(pass, cmd.count, cmd.instance_count, 0, 0, 0);
			else
				SDL_DrawGPUPrimitives(pass, cmd.count, cmd.instance_count, 0, 0);
		}
	}
	if (pass)
		goto invalid;
	return true;
invalid:
	if (pass)
		SDL_EndGPURenderPass(pass);
	return SDL_SetError("Invalid VRX Tier 2 command list");
}
