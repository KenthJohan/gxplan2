#include "vrx/vrx_t2_sdlgpu.h"
#include <string.h>

bool vrx_t2_sdlgpu_init(vrx_t2_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame)
{
	if (!backend)
		return SDL_SetError("Invalid VRX backend");
	memset(backend, 0, sizeof(*backend));
	if (!device || !window || !vrx_gring_allocator_init(&backend->ring, bytes_per_frame))
		return SDL_SetError("Invalid VRX backend or ring size (must be a nonzero multiple of 256)");
	backend->device              = device;
	backend->window              = window;
	backend->clear_color         = (SDL_FColor){0.05f, 0.06f, 0.09f, 1.0f};
	if (!vrx_transforms_init(&backend->transforms, &backend->ring)) {
		SDL_SetError("VRX transform registry initialization failed");
		goto fail;
	}
	SDL_GPUBufferCreateInfo info = {
	.usage = SDL_GPU_BUFFERUSAGE_VERTEX,
	.size  = bytes_per_frame * VRX_FRAMES_IN_FLIGHT,
	};
	backend->buffers[VRX_DYNAMIC_VERTEX_BUFFER] = (vrx_sdlgpu_buffer_t){SDL_CreateGPUBuffer(device, &info), info.size, info.usage, 0};
	if (!backend->buffers[VRX_DYNAMIC_VERTEX_BUFFER].buffer)
		goto fail;
	info.usage          = SDL_GPU_BUFFERUSAGE_INDEX;
	backend->buffers[VRX_DYNAMIC_INDEX_BUFFER] = (vrx_sdlgpu_buffer_t){SDL_CreateGPUBuffer(device, &info), info.size, info.usage, 2};
	if (!backend->buffers[VRX_DYNAMIC_INDEX_BUFFER].buffer)
		goto fail;
	info.usage          = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
	backend->buffers[VRX_DYNAMIC_STORAGE_BUFFER] = (vrx_sdlgpu_buffer_t){SDL_CreateGPUBuffer(device, &info), info.size, info.usage, 0};
	if (!backend->buffers[VRX_DYNAMIC_STORAGE_BUFFER].buffer)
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
	if (!backend || !backend->device || handle < VRX_DYNAMIC_BUFFER_COUNT || handle >= VRX_MAX_GPU_BUFFERS ||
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
	if (!vrx_transforms_begin(&backend->transforms, slot, mapped)) {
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
	vrx_transforms_fini(&backend->transforms);
	/* SDL defers destruction of resources referenced by submitted commands. */
	for (size_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		if (backend->fences[i])
			SDL_ReleaseGPUFence(backend->device, backend->fences[i]);
		if (backend->transfers[i])
			SDL_ReleaseGPUTransferBuffer(backend->device, backend->transfers[i]);
	}
	if (backend->buffers[VRX_DYNAMIC_VERTEX_BUFFER].buffer)
		SDL_ReleaseGPUBuffer(backend->device, backend->buffers[VRX_DYNAMIC_VERTEX_BUFFER].buffer);
	if (backend->buffers[VRX_DYNAMIC_INDEX_BUFFER].buffer)
		SDL_ReleaseGPUBuffer(backend->device, backend->buffers[VRX_DYNAMIC_INDEX_BUFFER].buffer);
	if (backend->buffers[VRX_DYNAMIC_STORAGE_BUFFER].buffer)
		SDL_ReleaseGPUBuffer(backend->device, backend->buffers[VRX_DYNAMIC_STORAGE_BUFFER].buffer);
	memset(backend, 0, sizeof(*backend));
}

static bool vrx_validate_buffer(const vrx_t2_sdlgpu_t *backend, uint32_t handle, uint32_t offset, uint64_t bytes, SDL_GPUBufferUsageFlags usage)
{
	if (handle >= VRX_MAX_GPU_BUFFERS)
		return false;
	const vrx_sdlgpu_buffer_t *buffer = &backend->buffers[handle];
	if (!buffer->buffer || !(buffer->usage & usage) || offset > buffer->size || bytes > buffer->size - offset)
		return false;
	if (handle < VRX_DYNAMIC_BUFFER_COUNT) {
		uint32_t start, size;
		vrx_gring_get_dirty_range(&backend->ring, &start, &size);
		if (offset < start || offset > start + size || bytes > start + size - offset)
			return false;
	}
	return true;
}

static size_t vrx_t2_op_size(uint32_t op)
{
	switch (op) {
	case VRX_T2OP_BEGIN_RENDER_PASS:
	case VRX_T2OP_END_RENDER_PASS:
		return sizeof(vrx_t2cmd_op_t);
	case VRX_T2OP_BIND_PIPELINE:
	case VRX_T2OP_BIND_MATERIAL:
		return sizeof(vrx_t2cmd_bind_handle_t);
	case VRX_T2OP_BIND_VERTEX_BUFFER:
	case VRX_T2OP_BIND_INDEX_BUFFER:
		return sizeof(vrx_t2cmd_bind_buffer_t);
	case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		return sizeof(vrx_t2cmd_bind_handle_t);
	case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER:
		return sizeof(vrx_t2cmd_bind_storage_t);
	case VRX_T2OP_PUSH_MODEL_MATRIX:
		return sizeof(vrx_t2cmd_model_matrix_t);
	case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET:
		return sizeof(vrx_t2cmd_instance_index_offset_t);
	case VRX_T2OP_DRAW_INDEXED:
	case VRX_T2OP_DRAW_ARRAY:
		return sizeof(vrx_t2cmd_draw_t);
	default:
		return 0;
	}
}

static bool vrx_validate_commands(const vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list)
{
	if (!list || !list->buffer || !list->head || list->head > list->capacity)
		return SDL_SetError("Invalid VRX Tier 2 command list");
	bool                    pass = false, begun = false, pipeline = false, material = false, vertex = false, matrix = false, index = false;
	bool                    transform_table = false, index_table = false, instance_index_offset = false;
	vrx_t2cmd_bind_buffer_t index_binding = {0};
	uint32_t                instance_index_base = 0;
	size_t                  cursor        = 0;
	while (cursor < list->head) {
		vrx_t2cmd_op_t op;
		if (list->head - cursor < sizeof(op))
			goto invalid;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op.op);
		if (!size || size > list->head - cursor)
			goto invalid;
		const uint8_t *data = list->buffer + cursor;
		cursor += size;
		switch (op.op) {
		case VRX_T2OP_BEGIN_RENDER_PASS:
			if (pass)
				goto invalid;
			pass = begun = true;
			pipeline = material = vertex = matrix = index = false;
			transform_table = index_table = instance_index_offset = false;
			break;
		case VRX_T2OP_END_RENDER_PASS:
			if (!pass)
				goto invalid;
			pass = false;
			break;
		case VRX_T2OP_BIND_PIPELINE:
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass)
				goto invalid;
			if (op.op == VRX_T2OP_BIND_PIPELINE) {
				if (!backend->pipelines || cmd.handle >= backend->pipeline_count || !backend->pipelines[cmd.handle])
					return SDL_SetError("Invalid VRX pipeline or material");
				pipeline = true;
				material = false;
			} else {
				if (!pipeline || !backend->materials || cmd.handle >= backend->material_count ||
				    (backend->materials[cmd.handle].fragment_sampler_count && !backend->materials[cmd.handle].fragment_samplers))
					return SDL_SetError("Invalid VRX pipeline or material");
				material = true;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER: {
			vrx_t2cmd_bind_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass)
				goto invalid;
			if (op.op == VRX_T2OP_BIND_VERTEX_BUFFER) {
				if (!vrx_validate_buffer(backend, cmd.handle, cmd.byte_offset, 1, SDL_GPU_BUFFERUSAGE_VERTEX))
					return SDL_SetError("Invalid VRX vertex buffer or draw count");
				vertex = true;
			} else {
				if (cmd.handle >= VRX_MAX_GPU_BUFFERS)
					return SDL_SetError("Invalid VRX index buffer, offset, count or index size");
				const vrx_sdlgpu_buffer_t *buffer = &backend->buffers[cmd.handle];
				if ((buffer->index_size != 2 && buffer->index_size != 4) ||
				    cmd.byte_offset % buffer->index_size ||
				    !vrx_validate_buffer(backend, cmd.handle, cmd.byte_offset, buffer->index_size, SDL_GPU_BUFFERUSAGE_INDEX))
					return SDL_SetError("Invalid VRX index buffer, offset, count or index size");
				index_binding = cmd;
				index         = true;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER: {
			vrx_t2cmd_bind_handle_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || cmd.handle != VRX_DYNAMIC_STORAGE_BUFFER ||
			    cmd.handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[cmd.handle].buffer ||
			    !(backend->buffers[cmd.handle].usage & SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ))
				return SDL_SetError("Invalid VRX transform storage buffer");
			transform_table = true;
			break;
		}
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || cmd.handle != VRX_DYNAMIC_STORAGE_BUFFER ||
			    cmd.slot != 1 || cmd.handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[cmd.handle].buffer ||
			    !(backend->buffers[cmd.handle].usage & SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ))
				return SDL_SetError("Invalid VRX instance-index storage buffer");
			index_table = true;
			break;
		}
		case VRX_T2OP_PUSH_MODEL_MATRIX:
			if (!pass)
				goto invalid;
			matrix = true;
			break;
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
			vrx_t2cmd_instance_index_offset_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !index_table)
				goto invalid;
			instance_index_offset = true;
			instance_index_base = cmd.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED:
		case VRX_T2OP_DRAW_ARRAY: {
			vrx_t2cmd_draw_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !pipeline || !material || !vertex ||
			    (op.op == VRX_T2OP_DRAW_INDEXED ?
			        (!index || !transform_table || !index_table || !instance_index_offset) : !matrix))
				goto invalid;
			if (!cmd.count || !cmd.instance_count)
				return SDL_SetError("Invalid VRX vertex buffer or draw count");
			if (op.op == VRX_T2OP_DRAW_INDEXED) {
				uint64_t index_offset = (uint64_t)instance_index_base * sizeof(vrx_t2_instance_index_t);
				uint32_t storage_handle = VRX_DYNAMIC_STORAGE_BUFFER;
				if (!backend->ring.mapped_base)
					return SDL_SetError("Invalid VRX transform staging data");
				if (index_offset > UINT32_MAX ||
				    !vrx_validate_buffer(backend, storage_handle, (uint32_t)index_offset,
				        (uint64_t)cmd.instance_count * sizeof(vrx_t2_instance_index_t), SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ))
					return SDL_SetError("Invalid VRX instance-index range");
				uint32_t dirty_start, dirty_size;
				vrx_gring_get_dirty_range(&backend->ring, &dirty_start, &dirty_size);
				const vrx_t2_instance_index_t *indices = (const vrx_t2_instance_index_t *)(backend->ring.mapped_base +
				    ((uint32_t)index_offset - dirty_start));
				for (uint32_t i = 0; i < cmd.instance_count; ++i) {
					uint64_t matrix_offset = (uint64_t)indices[i].index * sizeof(float[16]);
					if (matrix_offset > UINT32_MAX || !vrx_transforms_valid(&backend->transforms, indices[i].index, 1) ||
					    !vrx_validate_buffer(backend, storage_handle, (uint32_t)matrix_offset,
					        sizeof(float[16]), SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ))
						return SDL_SetError("Invalid VRX transform index in instance list");
				}
				if (!index || !vrx_validate_buffer(backend, index_binding.handle, index_binding.byte_offset,
				              (uint64_t)cmd.count * backend->buffers[index_binding.handle].index_size, SDL_GPU_BUFFERUSAGE_INDEX))
					return SDL_SetError("Invalid VRX index buffer, offset, count or index size");
			}
			matrix = instance_index_offset = false;
			break;
		}
		default:
			goto invalid;
		}
	}
	if (pass || !begun)
		goto invalid;
	return true;
invalid:
	return SDL_SetError("Invalid VRX Tier 2 command list");
}

bool vrx_t2_sdlgpu_submit(vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list)
{
	if (!backend || !backend->device || !backend->frame_active)
		return SDL_SetError("Invalid VRX frame");
	if (!vrx_validate_commands(backend, list))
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
	if (!commands) {
		return false;
	}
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
			SDL_GPUBufferRegion           dest   = {backend->buffers[VRX_DYNAMIC_VERTEX_BUFFER].buffer, offset, size};
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			dest.buffer = backend->buffers[VRX_DYNAMIC_INDEX_BUFFER].buffer;
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			dest.buffer = backend->buffers[VRX_DYNAMIC_STORAGE_BUFFER].buffer;
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			SDL_EndGPUCopyPass(copy);
		}
	}
	if (swapchain && ok)
		ok = vrx_t2_sdlgpu_execute(backend, commands, swapchain, list);
	backend->fences[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	if (!backend->fences[slot]) {
		backend->submission_failed = true;
		return false;
	}
	backend->frame_index = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	return ok;
}


static bool execute_op(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands,
	SDL_GPUColorTargetInfo *target, SDL_GPURenderPass **pass, vrx_t2op_t op,
	const uint8_t *data)
{
	if (op != VRX_T2OP_BEGIN_RENDER_PASS && op != VRX_T2OP_END_RENDER_PASS && !*pass)
		goto invalid;

	switch (op) {
	case VRX_T2OP_BEGIN_RENDER_PASS:
		if (*pass)
			goto invalid;
		*pass = SDL_BeginGPURenderPass(commands, target, 1, NULL);
		if (!*pass)
			return false;
		target->load_op = SDL_GPU_LOADOP_LOAD;
		break;
	case VRX_T2OP_END_RENDER_PASS:
		if (!*pass)
			goto invalid;
		SDL_EndGPURenderPass(*pass);
		*pass = NULL;
		break;
	case VRX_T2OP_BIND_PIPELINE: {
		vrx_t2cmd_bind_handle_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		if (cmd.handle >= backend->pipeline_count || !backend->pipelines ||
		    !backend->pipelines[cmd.handle])
			goto invalid;
		SDL_BindGPUGraphicsPipeline(*pass, backend->pipelines[cmd.handle]);
		break;
	}
	case VRX_T2OP_BIND_MATERIAL: {
		vrx_t2cmd_bind_handle_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		if (cmd.handle >= backend->material_count || !backend->materials)
			goto invalid;
		const vrx_sdlgpu_material_t *material = &backend->materials[cmd.handle];
		if (material->fragment_sampler_count && !material->fragment_samplers)
			goto invalid;
		if (material->fragment_sampler_count)
			SDL_BindGPUFragmentSamplers(*pass, 0, material->fragment_samplers, material->fragment_sampler_count);
		break;
	}
	case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER: {
		vrx_t2cmd_bind_handle_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		uint32_t handle = cmd.handle;
		if (handle != VRX_DYNAMIC_STORAGE_BUFFER ||
		    handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[handle].buffer ||
		    !(backend->buffers[handle].usage & SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ))
			goto invalid;
		SDL_GPUBuffer *buffer = backend->buffers[handle].buffer;
		SDL_BindGPUVertexStorageBuffers(*pass, 0, &buffer, 1);
		break;
	}
	case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
		vrx_t2cmd_bind_storage_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		if (cmd.handle != VRX_DYNAMIC_STORAGE_BUFFER ||
		    cmd.slot > 1 || cmd.handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[cmd.handle].buffer ||
		    !(backend->buffers[cmd.handle].usage & SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ))
			goto invalid;
		SDL_GPUBuffer *buffer = backend->buffers[cmd.handle].buffer;
		SDL_BindGPUVertexStorageBuffers(*pass, cmd.slot, &buffer, 1);
		break;
	}
	case VRX_T2OP_BIND_VERTEX_BUFFER: {
		vrx_t2cmd_bind_buffer_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		if (cmd.handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[cmd.handle].buffer)
			goto invalid;
		const vrx_sdlgpu_buffer_t *buffer = &backend->buffers[cmd.handle];
		if (cmd.byte_offset >= buffer->size || !(buffer->usage & SDL_GPU_BUFFERUSAGE_VERTEX))
			goto invalid;
		SDL_GPUBufferBinding binding = {buffer->buffer, cmd.byte_offset};
		SDL_BindGPUVertexBuffers(*pass, 0, &binding, 1);
		break;
	}
	case VRX_T2OP_BIND_INDEX_BUFFER: {
		vrx_t2cmd_bind_buffer_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		if (cmd.handle >= VRX_MAX_GPU_BUFFERS || !backend->buffers[cmd.handle].buffer)
			goto invalid;
		const vrx_sdlgpu_buffer_t *buffer = &backend->buffers[cmd.handle];
		if (cmd.byte_offset >= buffer->size || !(buffer->usage & SDL_GPU_BUFFERUSAGE_INDEX) ||
		    (buffer->index_size != 2 && buffer->index_size != 4) ||
		    cmd.byte_offset % buffer->index_size)
			goto invalid;
		SDL_GPUBufferBinding binding = {buffer->buffer, cmd.byte_offset};
		SDL_BindGPUIndexBuffer(*pass, &binding, buffer->index_size == 2 ?
			SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
		break;
	}
	case VRX_T2OP_PUSH_MODEL_MATRIX: {
		vrx_t2cmd_model_matrix_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_PushGPUVertexUniformData(commands, 0, cmd.matrix, sizeof(cmd.matrix));
		break;
	}
	case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
		vrx_t2cmd_instance_index_offset_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_PushGPUVertexUniformData(commands, 0, &cmd.index, sizeof(cmd.index));
		break;
	}
	case VRX_T2OP_DRAW_INDEXED: {
		vrx_t2cmd_draw_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_DrawGPUIndexedPrimitives(*pass, cmd.count, cmd.instance_count, 0, 0, 0);
		break;
	}
	case VRX_T2OP_DRAW_ARRAY: {
		vrx_t2cmd_draw_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_DrawGPUPrimitives(*pass, cmd.count, cmd.instance_count, 0, 0);
		break;
	}
	default:
		goto invalid;
	}
	return true;
invalid:
	return SDL_SetError("Invalid VRX Tier 2 command list");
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
		size_t size = vrx_t2_op_size(op.op);
		if (!size || size > list->head - cursor)
			goto invalid;
		const uint8_t *data = list->buffer + cursor;
		cursor += size;
		if (!execute_op(backend, commands, &target, &pass, (vrx_t2op_t)op.op, data)) {
			if (pass)
				SDL_EndGPURenderPass(pass);
			return false;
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
