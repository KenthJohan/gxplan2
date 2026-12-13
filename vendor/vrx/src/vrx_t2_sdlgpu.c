#include "vrx/vrx_t2_sdlgpu.h"
#include "resources/registry.h"
#include "attachment.h"
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_timer.h>

struct vrx_sdlgpu_state {
	SDL_GPUDevice         *device;
	SDL_Window            *window;
	SDL_GPUTransferBuffer *transfers[VRX_FRAMES_IN_FLIGHT];
	SDL_GPUFence          *fences[VRX_FRAMES_IN_FLIGHT];
	uint32_t               slot;
	bool                   submission_failed;
	uint64_t               frame_start_ns;
};

static void *create_buffer(void *device, const vrx_buffer_desc_t *desc)
{
	if (desc->memory == VRX_MEMORY_GPU) {
		SDL_GPUBufferCreateInfo info = {.size = desc->byte_size};
		switch (desc->usage) {
		case VRX_BUFFER_VERTEX:
			info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
			break;
		case VRX_BUFFER_INDEX:
			info.usage = SDL_GPU_BUFFERUSAGE_INDEX;
			break;
		case VRX_BUFFER_STORAGE:
			info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
			break;
		default:
			return NULL;
		}
		SDL_GPUBuffer *buffer = SDL_CreateGPUBuffer(device, &info);
		if (buffer && desc->debug_name)
			SDL_SetGPUBufferName(device, buffer, desc->debug_name);
		return buffer;
	}
	SDL_GPUTransferBufferCreateInfo info = {
	.usage = desc->memory == VRX_MEMORY_UPLOAD ? SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD : SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
	.size  = desc->byte_size,
	};
	return SDL_CreateGPUTransferBuffer(device, &info);
}

static void destroy_buffer(void *device, vrx_memory_class_t memory, void *native)
{
	if (memory == VRX_MEMORY_GPU)
		SDL_ReleaseGPUBuffer(device, native);
	else
		SDL_ReleaseGPUTransferBuffer(device, native);
}

bool vrx_t2_sdlgpu_init(vrx_t2_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, const vrx_frame_limits_t *limits)
{
	if (!backend)
		return SDL_SetError("Invalid VRX backend");
	memset(backend, 0, sizeof(*backend));
	if (!device || !window)
		return SDL_SetError("Invalid VRX device or window");
	vrx_sdlgpu_state_t *state = calloc(1, sizeof(*state));
	if (!state)
		return SDL_SetError("VRX backend allocation failed");
	backend->state = state;
	state->device  = device;
	state->window  = window;
	if (!vrx_gring_allocator_init(&backend->ring, limits)) {
		SDL_SetError("VRX frame allocator initialization failed");
		goto fail;
	}
	if (!vrx_transforms_init(&backend->transforms, &backend->ring)) {
		SDL_SetError("VRX transform registry initialization failed");
		goto fail;
	}
	vrx_buffer_ops_t ops = {device, create_buffer, destroy_buffer};
	backend->resources   = vrx_registry_create(ops, &backend->ring);
	if (!backend->resources)
		goto fail;
	SDL_GPUTransferBufferCreateInfo transfer_info = {
	.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
	.size  = limits->staging_bytes,
	};
	for (size_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		state->transfers[i] = SDL_CreateGPUTransferBuffer(device, &transfer_info);
		if (!state->transfers[i])
			goto fail;
	}
	return true;
fail:
	vrx_t2_sdlgpu_fini(backend);
	return false;
}

bool vrx_t2_sdlgpu_import_buffer(vrx_t2_sdlgpu_t *backend, SDL_GPUBuffer *buffer,
const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out)
{
	if (!backend || !vrx_registry_import(backend->resources, buffer, desc, out))
		return SDL_SetError("VRX buffer import failed");
	return true;
}

static bool complete_slot(vrx_t2_sdlgpu_t *backend, uint32_t slot)
{
	vrx_sdlgpu_state_t *state = backend->state;
	if (!state->fences[slot])
		return true;
	if (!SDL_WaitForGPUFences(state->device, true, &state->fences[slot], 1))
		return false;
	SDL_ReleaseGPUFence(state->device, state->fences[slot]);
	state->fences[slot] = NULL;
	vrx_registry_complete(backend->resources, slot);
	return true;
}

bool vrx_t2_sdlgpu_begin(vrx_t2_sdlgpu_t *backend)
{
	if (!backend || !backend->state || backend->ring.mapped_base || backend->state->submission_failed)
		return SDL_SetError("Invalid VRX frame begin");
	vrx_sdlgpu_state_t *state = backend->state;
	state->frame_start_ns     = SDL_GetTicksNS();
	backend->cpu_frame_ns     = 0;
	uint32_t slot             = state->slot;
	if (!complete_slot(backend, slot))
		return false;
	void *mapped = SDL_MapGPUTransferBuffer(state->device, state->transfers[slot], false);
	if (!mapped)
		return false;
	if (!vrx_transforms_begin(&backend->transforms, slot, mapped)) {
		SDL_UnmapGPUTransferBuffer(state->device, state->transfers[slot]);
		return SDL_SetError("Invalid VRX ring state");
	}
	vrx_registry_begin(backend->resources);
	return true;
}

static void unmap(vrx_t2_sdlgpu_t *backend)
{
	vrx_sdlgpu_state_t *state = backend->state;
	SDL_UnmapGPUTransferBuffer(state->device, state->transfers[state->slot]);
	backend->ring.mapped_base = NULL;
}

bool vrx_t2_sdlgpu_cancel(vrx_t2_sdlgpu_t *backend)
{
	if (!backend || !backend->state || !backend->ring.mapped_base)
		return SDL_SetError("No active VRX frame");
	unmap(backend);
	vrx_registry_end(backend->resources, false);
	return true;
}

bool vrx_t2_sdlgpu_fini(vrx_t2_sdlgpu_t *backend)
{
	if (!backend || !backend->state)
		return true;
	vrx_sdlgpu_state_t *state = backend->state;
	if (backend->ring.mapped_base)
		vrx_t2_sdlgpu_cancel(backend);
	if (state->submission_failed) {
		/* Submission produced no fence. Only device idle proves completion. */
		if (!SDL_WaitForGPUIdle(state->device))
			return false;
		vrx_registry_complete(backend->resources, state->slot);
	}
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
		if (!complete_slot(backend, i))
			return false;
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
		if (state->transfers[i])
			SDL_ReleaseGPUTransferBuffer(state->device, state->transfers[i]);
	if (backend->resources)
		vrx_registry_destroy(backend->resources);
	vrx_transforms_fini(&backend->transforms);
	vrx_gring_allocator_fini(&backend->ring);
	free(state);
	memset(backend, 0, sizeof(*backend));
	return true;
}

/* Private trust boundary between full validation and unchecked dispatch. */
typedef struct {
	const vrx_t2cmd_list_t *list;
	uint32_t                slot;
} vrx_validated_frame_t;

static const char *vrx_validate_commands(const vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list,
vrx_validated_frame_t *validated)
{
	if (!list || !list->buffer || !list->head || list->head > list->capacity)
		return "Invalid VRX Tier 2 command list";
	const vrx_upload_plan_t *plan = backend->ring.uploads;
	if (!backend->ring.mapped_base || backend->ring.frame_index != backend->state->slot ||
	    !vrx_registry_active(backend->resources, list->ring, list->generation) ||
	    plan->state != VRX_FROZEN || list->plan_revision != plan->revision || list->staging_size != plan->used.staging)
		return "Stale VRX frame command list";
	bool                    pass = false, begun = false, pipeline = false, material = false, vertex = false, matrix = false, index = false;
	bool                    copy = false, copied = false, stored = false;
	uint32_t                next_upload = 0, next_table = plan->producers.count;
	bool                    transform_table = false, index_table = false, instance_index_offset = false;
	vrx_t2cmd_bind_buffer_t vertex_binding = {0}, index_binding = {0};
	uint32_t                instance_index_base = 0;
	size_t                  cursor              = 0;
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
		case VRX_T2OP_BEGIN_COPY_PASS:
			if (copy || copied || pass || begun || !plan->used.count)
				goto invalid;
			copy = true;
			break;
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!copy || !vrx_uploads_match(&backend->ring, &next_upload, cmd.source_generation,
			             cmd.source_offset, cmd.destination))
				goto invalid;
			break;
		}
		case VRX_T2OP_END_COPY_PASS:
			if (!copy || next_upload != plan->used.count)
				goto invalid;
			copy   = false;
			copied = true;
			break;
		case VRX_T2OP_BEGIN_RENDER_PASS: {
			vrx_t2cmd_render_pass_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (pass || copy || (plan->used.count && !copied) || !vrx_color_valid(cmd.color, stored))
				goto invalid;
			stored = cmd.color.store == VRX_STORE;
			pass = begun = true;
			pipeline = material = vertex = matrix = index = false;
			transform_table = index_table = instance_index_offset = false;
			break;
		}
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
					return "Invalid VRX pipeline or material";
				pipeline = true;
				material = vertex = matrix = index = false;
				transform_table = index_table = instance_index_offset = false;
			} else {
				if (!pipeline || !backend->materials || cmd.handle >= backend->material_count ||
				    (backend->materials[cmd.handle].fragment_sampler_count && !backend->materials[cmd.handle].fragment_samplers))
					return "Invalid VRX pipeline or material";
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
				if (!vrx_registry_binding(backend->resources, cmd.slice, cmd.element_size, VRX_BUFFER_VERTEX))
					return "Invalid VRX vertex buffer binding";
				vertex_binding = cmd;
				vertex         = true;
			} else {
				if (!vrx_registry_binding(backend->resources, cmd.slice, cmd.element_size, VRX_BUFFER_INDEX))
					return "Invalid VRX index buffer binding";
				index_binding = cmd;
				index         = true;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			bool instances = op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER;
			if (!pass || cmd.buffer.id != plan->buffers[VRX_FRAME_STORAGE].id ||
			    cmd.slot != (uint32_t)instances)
				return "Invalid VRX storage buffer binding";
			if (instances)
				index_table = true;
			else
				transform_table = true;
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
			instance_index_base   = cmd.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED:
		case VRX_T2OP_DRAW_ARRAY: {
			vrx_t2cmd_draw_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !pipeline || !material || !vertex ||
			    (op.op == VRX_T2OP_DRAW_INDEXED ?
			     (!index || !transform_table || !index_table || !instance_index_offset) :
			     !matrix))
				goto invalid;
			vrx_t2cmd_bind_buffer_t binding = op.op == VRX_T2OP_DRAW_INDEXED ? index_binding : vertex_binding;
			if (!cmd.count || !cmd.instance_count || cmd.count > binding.slice.byte_size / binding.element_size)
				return "Invalid VRX draw count";
			if (op.op == VRX_T2OP_DRAW_INDEXED) {
				/* Each indexed draw consumes its own compiler reservation.
				 * Storage offsets cannot address the independent CPU mapping. */
				if (next_table == plan->used.count)
					return "Missing VRX instance-index table";
				const vrx_upload_request_t *table = &plan->requests[next_table++];
				if (table->arena != VRX_FRAME_STORAGE ||
				    table->destination_offset != (uint64_t)instance_index_base * sizeof(vrx_t2_instance_index_t) ||
				    table->bytes != (uint64_t)cmd.instance_count * sizeof(vrx_t2_instance_index_t))
					return "Invalid VRX instance-index range";
				const vrx_t2_instance_index_t *indices = (const vrx_t2_instance_index_t *)(backend->ring.mapped_base + table->source_offset);
				for (uint32_t i = 0; i < cmd.instance_count; ++i)
					if (!vrx_transforms_valid(&backend->transforms, indices[i].index, 1))
						return "Invalid VRX transform index in instance list";
			}
			matrix = instance_index_offset = false;
			break;
		}
		default:
			goto invalid;
		}
	}
	if (pass || copy || !begun || (plan->used.count && !copied) || next_table != plan->used.count)
		goto invalid;
	*validated = (vrx_validated_frame_t){list, backend->state->slot};
	return NULL;
invalid:
	return "Invalid VRX Tier 2 command list";
}

static bool vrx_t2_sdlgpu_replay(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands,
SDL_GPUTexture *swapchain, const vrx_validated_frame_t *frame);

bool vrx_t2_sdlgpu_submit(vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list)
{
	if (!backend || !backend->state || !backend->ring.mapped_base)
		return SDL_SetError("Invalid VRX frame");
	vrx_sdlgpu_state_t   *state = backend->state;
	vrx_validated_frame_t frame;
	const char           *error = vrx_validate_commands(backend, list, &frame);
	if (error)
		return SDL_SetError("%s", error);

	uint32_t slot = frame.slot;
	unmap(backend);

	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(state->device);
	if (!commands) {
		vrx_registry_end(backend->resources, false);
		return false;
	}
	SDL_GPUTexture *target = backend->offscreen_target;
	if (!target && !SDL_WaitAndAcquireGPUSwapchainTexture(commands, state->window, &target, NULL, NULL)) {
		SDL_CancelGPUCommandBuffer(commands);
		vrx_registry_end(backend->resources, false);
		return false;
	}
	bool ok             = !target || vrx_t2_sdlgpu_replay(backend, commands, target, &frame);
	state->fences[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	/* A partial replay may reference any recorded buffer. A skipped frame
	 * has no GPU references even though SDL still submits an empty buffer. */
	vrx_registry_end(backend->resources, target != NULL);
	if (!state->fences[slot]) {
		state->submission_failed = true;
		return false;
	}
	state->slot = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	if (ok)
		backend->cpu_frame_ns = SDL_GetTicksNS() - state->frame_start_ns;
	return ok;
}

static bool execute_op(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands,
SDL_GPUColorTargetInfo *target, SDL_GPURenderPass **pass, vrx_t2op_t op,
const uint8_t *data)
{
	switch (op) {
	case VRX_T2OP_BEGIN_RENDER_PASS: {
		vrx_t2cmd_render_pass_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		target->clear_color = (SDL_FColor){cmd.color.clear[0], cmd.color.clear[1], cmd.color.clear[2], cmd.color.clear[3]};
		target->load_op     = cmd.color.load == VRX_CLEAR ? SDL_GPU_LOADOP_CLEAR :
		                      cmd.color.load == VRX_LOAD  ? SDL_GPU_LOADOP_LOAD :
		                                                    SDL_GPU_LOADOP_DONT_CARE;
		target->store_op    = cmd.color.store == VRX_STORE ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
		*pass               = SDL_BeginGPURenderPass(commands, target, 1, NULL);
		return *pass != NULL;
	}
	case VRX_T2OP_END_RENDER_PASS:
		SDL_EndGPURenderPass(*pass);
		*pass = NULL;
		break;
	case VRX_T2OP_BIND_PIPELINE: {
		vrx_t2cmd_bind_handle_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_BindGPUGraphicsPipeline(*pass, backend->pipelines[cmd.handle]);
		break;
	}
	case VRX_T2OP_BIND_MATERIAL: {
		vrx_t2cmd_bind_handle_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		const vrx_sdlgpu_material_t *material = &backend->materials[cmd.handle];
		if (material->fragment_sampler_count)
			SDL_BindGPUFragmentSamplers(*pass, 0, material->fragment_samplers, material->fragment_sampler_count);
		break;
	}
	case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
	case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
		vrx_t2cmd_bind_storage_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUBuffer *buffer = vrx_registry_native(backend->resources, cmd.buffer);
		SDL_BindGPUVertexStorageBuffers(*pass, cmd.slot, &buffer, 1);
		break;
	}
	case VRX_T2OP_BIND_VERTEX_BUFFER: {
		vrx_t2cmd_bind_buffer_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUBufferBinding binding = {vrx_registry_native(backend->resources, cmd.slice.buffer), cmd.slice.byte_offset};
		SDL_BindGPUVertexBuffers(*pass, 0, &binding, 1);
		break;
	}
	case VRX_T2OP_BIND_INDEX_BUFFER: {
		vrx_t2cmd_bind_buffer_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUBufferBinding binding = {vrx_registry_native(backend->resources, cmd.slice.buffer), cmd.slice.byte_offset};
		SDL_BindGPUIndexBuffer(*pass, &binding, cmd.element_size == VRX_INDEX_U16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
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
	case VRX_T2OP_BEGIN_COPY_PASS:
	case VRX_T2OP_UPLOAD_BUFFER:
	case VRX_T2OP_END_COPY_PASS:
		break;
	}
	return true;
}

static bool vrx_t2_sdlgpu_replay(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands,
SDL_GPUTexture *swapchain, const vrx_validated_frame_t *frame)
{
	SDL_GPUColorTargetInfo target = {
	.texture = swapchain,
	};
	SDL_GPURenderPass      *pass   = NULL;
	SDL_GPUCopyPass        *copy   = NULL;
	const vrx_t2cmd_list_t *list   = frame->list;
	size_t                  cursor = 0;
	while (cursor < list->head) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		size_t         size = vrx_t2_op_size(op.op);
		const uint8_t *data = list->buffer + cursor;
		cursor += size;
		switch (op.op) {
		case VRX_T2OP_BEGIN_COPY_PASS:
			copy = SDL_BeginGPUCopyPass(commands);
			if (!copy)
				return false;
			break;
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			SDL_GPUTransferBufferLocation source = {backend->state->transfers[frame->slot], cmd.source_offset};
			SDL_GPUBufferRegion           dest   = {vrx_registry_native(backend->resources, cmd.destination.buffer), cmd.destination.byte_offset, cmd.destination.byte_size};
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			break;
		}
		case VRX_T2OP_END_COPY_PASS:
			SDL_EndGPUCopyPass(copy);
			copy = NULL;
			break;
		default:
			if (!execute_op(backend, commands, &target, &pass, (vrx_t2op_t)op.op, data))
				return false;
			break;
		}
	}
	return true;
}
