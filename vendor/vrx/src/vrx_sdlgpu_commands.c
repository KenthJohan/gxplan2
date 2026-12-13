#include "vrx/vrx_sdlgpu.h"
#include "vrx_cmd_internal.h"
#include "vrx_sdlgpu_resource.h"
#include <stdlib.h>

typedef struct {
	vrx_swapchain_handle_t handle;
	SDL_Window *window;
	SDL_GPUTexture *texture;
	uint32_t width, height;
} vrx_acquired_swapchain_t;

static vrx_acquired_swapchain_t *find_swapchain(vrx_acquired_swapchain_t *swapchains,
    size_t count, vrx_swapchain_handle_t handle)
{
	for (size_t i = 0; i < count; ++i)
		if (swapchains[i].handle.slot == handle.slot && swapchains[i].handle.generation == handle.generation)
			return &swapchains[i];
	return NULL;
}

typedef struct {
	bool pass;
	bool pipeline_bound;
	bool index_bound;
	bool uses_swapchain;
	SDL_GPUTextureFormat color_format;
	SDL_GPUTextureFormat depth_format;
	SDL_GPUTexture *color;
	SDL_GPUTexture *depth;
	vrx_buffer_desc_t index_desc;
	uint32_t index_offset;
	uint32_t index_size;
	uint32_t vertex_buffers;
	uint32_t storage[2];
	uint32_t samplers[2];
	uint32_t uniforms[2];
	const vrx_pipeline_requirements_t *requirements;
} vrx_command_validation_t;

static SDL_GPUTextureFormat texture_format(vrx_texture_format_t format)
{
	switch (format) {
	case VRX_TEXTURE_RGBA8_UNORM:
		return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
	case VRX_TEXTURE_BGRA8_UNORM:
		return SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
	case VRX_TEXTURE_D32_FLOAT:
		return SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
	default:
		return SDL_GPU_TEXTUREFORMAT_INVALID;
	}
}

static bool pass_ops_valid(const vrx_render_pass_desc_t *pass)
{
	return pass->color_load >= VRX_LOAD && pass->color_load <= VRX_DISCARD &&
	    pass->color_store >= VRX_STORE && pass->color_store <= VRX_STORE_DISCARD &&
	    (!pass->depth.generation ||
	    (pass->depth_load >= VRX_LOAD && pass->depth_load <= VRX_DISCARD &&
	    pass->depth_store >= VRX_STORE && pass->depth_store <= VRX_STORE_DISCARD &&
	    pass->clear_depth >= 0.0f && pass->clear_depth <= 1.0f));
}

static bool validate_pass(vrx_sdlgpu_t *backend, const vrx_render_pass_desc_t *pass,
    vrx_command_validation_t *state)
{
	if (state->pass || !pass_ops_valid(pass) ||
	    (pass->swapchain.generation ? (pass->color.generation || pass->color.slot) : !pass->color.generation) ||
	    (!pass->swapchain.generation && pass->swapchain.slot) ||
	    (!pass->depth.generation && pass->depth.slot))
		return SDL_SetError("Invalid VRX render pass");
	vrx_texture_desc_t color = {0}, depth = {0};
	state->color = NULL;
	state->depth = NULL;
	if (pass->swapchain.generation) {
		SDL_Window *window;
		if (!vrx_sdlgpu_swapchain_resolve(backend, pass->swapchain, &window))
			return false;
		state->color_format = SDL_GetGPUSwapchainTextureFormat(backend->device, window);
		if (state->color_format == SDL_GPU_TEXTUREFORMAT_INVALID) {
			backend->backend_failed = true;
			return false;
		}
		state->uses_swapchain = true;
	} else {
		if (!vrx_sdlgpu_texture_resolve(backend, pass->color, &state->color, &color))
			return false;
		if (!(color.usage & VRX_TEXTURE_COLOR_TARGET))
			return SDL_SetError("VRX color attachment lacks color-target usage");
		state->color_format = texture_format(color.format);
	}
	state->depth_format = SDL_GPU_TEXTUREFORMAT_INVALID;
	if (pass->depth.generation) {
		if (!vrx_sdlgpu_texture_resolve(backend, pass->depth, &state->depth, &depth))
			return false;
		if (!(depth.usage & VRX_TEXTURE_DEPTH_TARGET) ||
		    (!pass->swapchain.generation && (color.width != depth.width || color.height != depth.height)))
			return SDL_SetError("Invalid VRX depth attachment or dimensions");
		state->depth_format = texture_format(depth.format);
	}
	state->pass = true;
	state->pipeline_bound = false;
	state->index_bound = false;
	state->vertex_buffers = 0;
	state->storage[0] = state->storage[1] = 0;
	state->samplers[0] = state->samplers[1] = 0;
	state->uniforms[0] = state->uniforms[1] = 0;
	return true;
}

static bool draw_bindings_valid(const vrx_command_validation_t *state)
{
	const vrx_pipeline_requirements_t *pipeline = state->requirements;
	return state->pass && state->pipeline_bound &&
	    (state->vertex_buffers & pipeline->vertex_buffers) == pipeline->vertex_buffers &&
	    (state->storage[0] & pipeline->vertex_storage) == pipeline->vertex_storage &&
	    (state->storage[1] & pipeline->fragment_storage) == pipeline->fragment_storage &&
	    (state->samplers[0] & pipeline->vertex_samplers) == pipeline->vertex_samplers &&
	    (state->samplers[1] & pipeline->fragment_samplers) == pipeline->fragment_samplers &&
	    (state->uniforms[0] & pipeline->vertex_uniforms) == pipeline->vertex_uniforms &&
	    (state->uniforms[1] & pipeline->fragment_uniforms) == pipeline->fragment_uniforms;
}

static bool validate_commands(vrx_sdlgpu_t *backend, const vrx_commands_t *list, bool *uses_swapchain)
{
	if (!list || !list->commands || list->count > list->capacity || list->data_size > list->data_capacity ||
	    (list->data_size && !list->data) || list->ring != &backend->ring ||
	    !backend->ring.mapped_base || list->generation != backend->ring.generation ||
	    backend->ring.frame_index != backend->frame_index)
		return SDL_SetError("Invalid or stale VRX command list");
	uint32_t dirty_offset, dirty_size;
	vrx_gring_get_dirty_range(&backend->ring, &dirty_offset, &dirty_size);
	vrx_command_validation_t state = {0};
	for (size_t i = 0; i < list->count; ++i) {
		const vrx_recorded_command_t *cmd = &list->commands[i];
		vrx_buffer_desc_t buffer;
		vrx_texture_desc_t texture;
		SDL_GPUTexture *texture_object;
		switch (cmd->op) {
		case VRX_CMD_UPLOAD:
			if (state.pass || !cmd->value.upload.size ||
			    ((cmd->value.upload.source | cmd->value.upload.destination | cmd->value.upload.size) & 3u) ||
			    cmd->value.upload.source < dirty_offset ||
			    cmd->value.upload.source - dirty_offset > dirty_size ||
			    cmd->value.upload.size > dirty_size - (cmd->value.upload.source - dirty_offset))
				return SDL_SetError("Invalid VRX upload source or pass state");
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.upload.buffer, NULL, &buffer))
				return false;
			if (cmd->value.upload.destination > buffer.size ||
			    cmd->value.upload.size > buffer.size - cmd->value.upload.destination)
				return SDL_SetError("Invalid VRX upload destination");
			break;
		case VRX_CMD_BEGIN_RENDER:
			if (!validate_pass(backend, &cmd->value.pass, &state))
				return false;
			break;
		case VRX_CMD_END_RENDER:
			if (!state.pass)
				return SDL_SetError("VRX render pass is not active");
			state.pass = false;
			break;
		case VRX_CMD_BIND_PIPELINE:
			if (!state.pass || !backend->graphics_pipelines || !backend->graphics_requirements ||
			    cmd->value.pipeline >= backend->graphics_pipeline_count)
				return SDL_SetError("Invalid VRX graphics pipeline");
			const vrx_sdlgpu_pipeline_t *pipeline = &backend->graphics_pipelines[cmd->value.pipeline];
			state.requirements = &backend->graphics_requirements[cmd->value.pipeline];
			if (!pipeline->pipeline || pipeline->color_format != state.color_format ||
			    pipeline->depth_format != state.depth_format ||
			    (state.requirements->vertex_uniforms & ~0xFu) || (state.requirements->fragment_uniforms & ~0xFu))
				return SDL_SetError("Invalid VRX pipeline formats or uniform slots");
			state.pipeline_bound = true;
			break;
		case VRX_CMD_BIND_VERTEX:
			if (!state.pass || !state.pipeline_bound || cmd->value.vertex.slot >= 32)
				return SDL_SetError("Invalid VRX vertex binding state");
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.vertex.buffer, NULL, &buffer))
				return false;
			if (!(buffer.usage & VRX_BUFFER_VERTEX) || cmd->value.vertex.offset >= buffer.size)
				return SDL_SetError("Invalid VRX vertex buffer usage or offset");
			state.vertex_buffers |= 1u << cmd->value.vertex.slot;
			break;
		case VRX_CMD_BIND_INDEX:
			if (!state.pass || !state.pipeline_bound ||
			    (cmd->value.index.size != 2 && cmd->value.index.size != 4))
				return SDL_SetError("Invalid VRX index binding state");
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.index.buffer, NULL, &buffer))
				return false;
			if (!(buffer.usage & VRX_BUFFER_INDEX) || cmd->value.index.offset % cmd->value.index.size ||
			    cmd->value.index.offset >= buffer.size)
				return SDL_SetError("Invalid VRX index buffer usage or offset");
			state.index_desc = buffer;
			state.index_offset = cmd->value.index.offset;
			state.index_size = cmd->value.index.size;
			state.index_bound = true;
			break;
		case VRX_CMD_BIND_STORAGE:
			if (!state.pass || !state.pipeline_bound || cmd->value.storage.slot >= 32 ||
			    (cmd->value.storage.stage != VRX_STAGE_VERTEX && cmd->value.storage.stage != VRX_STAGE_FRAGMENT))
				return SDL_SetError("Invalid VRX storage binding state");
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.storage.buffer, NULL, &buffer))
				return false;
			if (!(buffer.usage & VRX_BUFFER_GRAPHICS_STORAGE))
				return SDL_SetError("VRX buffer lacks graphics storage usage");
			state.storage[cmd->value.storage.stage] |= 1u << cmd->value.storage.slot;
			break;
		case VRX_CMD_BIND_SAMPLER:
			if (!state.pass || !state.pipeline_bound || cmd->value.sampler.slot >= 32 ||
			    (cmd->value.sampler.stage != VRX_STAGE_VERTEX && cmd->value.sampler.stage != VRX_STAGE_FRAGMENT) ||
			    !backend->samplers || cmd->value.sampler.sampler >= backend->sampler_count ||
			    !backend->samplers[cmd->value.sampler.sampler])
				return SDL_SetError("Invalid VRX sampler binding state");
			if (!vrx_sdlgpu_texture_resolve(backend, cmd->value.sampler.texture, &texture_object, &texture))
				return false;
			if (!(texture.usage & VRX_TEXTURE_SAMPLED) ||
			    texture_object == state.color || texture_object == state.depth)
				return SDL_SetError("Invalid VRX sampled texture usage");
			state.samplers[cmd->value.sampler.stage] |= 1u << cmd->value.sampler.slot;
			break;
		case VRX_CMD_UNIFORM:
			if (!state.pass || !state.pipeline_bound || cmd->value.uniform.slot >= 4 ||
			    (cmd->value.uniform.stage != VRX_STAGE_VERTEX && cmd->value.uniform.stage != VRX_STAGE_FRAGMENT) ||
			    !cmd->value.uniform.size || cmd->value.uniform.offset > list->data_size ||
			    cmd->value.uniform.size > list->data_size - cmd->value.uniform.offset)
				return SDL_SetError("Invalid VRX uniform data or binding state");
			state.uniforms[cmd->value.uniform.stage] |= 1u << cmd->value.uniform.slot;
			break;
		case VRX_CMD_DRAW:
		case VRX_CMD_DRAW_INDEXED:
			if (!draw_bindings_valid(&state) || !cmd->value.draw.count || !cmd->value.draw.instances)
				return SDL_SetError("Invalid VRX draw state");
			if (cmd->op == VRX_CMD_DRAW_INDEXED &&
			    (!state.index_bound ||
			    ((uint64_t)cmd->value.draw.first + cmd->value.draw.count) * state.index_size >
			    state.index_desc.size - state.index_offset))
				return SDL_SetError("Invalid VRX indexed draw range");
			break;
		default:
			return SDL_SetError("Unknown VRX command");
		}
	}
	if (state.pass)
		return SDL_SetError("Unclosed VRX render pass");
	*uses_swapchain = state.uses_swapchain;
	return true;
}

static bool validate_swapchain_extent(vrx_sdlgpu_t *backend, const vrx_commands_t *list,
    vrx_acquired_swapchain_t *swapchains, size_t count)
{
	for (size_t i = 0; i < list->count; ++i) {
		const vrx_recorded_command_t *cmd = &list->commands[i];
		if (cmd->op == VRX_CMD_BEGIN_RENDER && cmd->value.pass.swapchain.generation && cmd->value.pass.depth.generation) {
			vrx_acquired_swapchain_t *swapchain = find_swapchain(swapchains, count, cmd->value.pass.swapchain);
			if (!swapchain || !swapchain->texture)
				continue;
			vrx_texture_desc_t depth;
			if (!vrx_sdlgpu_texture_resolve(backend, cmd->value.pass.depth, NULL, &depth))
				return false;
			if (depth.width != swapchain->width || depth.height != swapchain->height)
				return SDL_SetError("VRX depth attachment does not match swapchain extent");
		}
	}
	return true;
}

static SDL_GPULoadOp load_op(vrx_load_op_t op)
{
	static const SDL_GPULoadOp values[] = {SDL_GPU_LOADOP_LOAD, SDL_GPU_LOADOP_CLEAR, SDL_GPU_LOADOP_DONT_CARE};
	return values[op];
}

static SDL_GPUStoreOp store_op(vrx_store_op_t op)
{
	static const SDL_GPUStoreOp values[] = {SDL_GPU_STOREOP_STORE, SDL_GPU_STOREOP_DONT_CARE};
	return values[op];
}

static bool replay_commands(vrx_sdlgpu_t *backend, const vrx_commands_t *list,
    SDL_GPUCommandBuffer *commands, vrx_acquired_swapchain_t *swapchains, size_t swapchain_count)
{
	SDL_GPURenderPass *pass = NULL;
	bool skip_pass = false;
	uint32_t dirty_offset, dirty_size;
	vrx_gring_get_dirty_range(&backend->ring, &dirty_offset, &dirty_size);
	(void)dirty_size;
	for (size_t i = 0; i < list->count; ++i) {
		const vrx_recorded_command_t *cmd = &list->commands[i];
		if (skip_pass) {
			if (cmd->op == VRX_CMD_END_RENDER)
				skip_pass = false;
			continue;
		}
		SDL_GPUBuffer *buffer;
		SDL_GPUTexture *texture;
		switch (cmd->op) {
		case VRX_CMD_UPLOAD: {
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.upload.buffer, &buffer, NULL))
				return false;
			SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
			if (!copy)
				return false;
			SDL_GPUTransferBufferLocation source = {
				backend->transfers[backend->frame_index], cmd->value.upload.source - dirty_offset
			};
			SDL_GPUBufferRegion destination = {
				buffer, cmd->value.upload.destination, cmd->value.upload.size
			};
			SDL_UploadToGPUBuffer(copy, &source, &destination, false);
			SDL_EndGPUCopyPass(copy);
			break;
		}
		case VRX_CMD_BEGIN_RENDER: {
			const vrx_render_pass_desc_t *desc = &cmd->value.pass;
			if (desc->swapchain.generation) {
				vrx_acquired_swapchain_t *swapchain = find_swapchain(swapchains, swapchain_count, desc->swapchain);
				if (!swapchain)
					return SDL_SetError("Missing VRX acquired swapchain");
				texture = swapchain->texture;
				if (!texture) {
					skip_pass = true;
					break;
				}
			} else if (!vrx_sdlgpu_texture_resolve(backend, desc->color, &texture, NULL))
				return false;
			SDL_GPUColorTargetInfo color = {
				.texture = texture,
				.clear_color = {desc->clear_color[0], desc->clear_color[1], desc->clear_color[2], desc->clear_color[3]},
				.load_op = load_op(desc->color_load),
				.store_op = store_op(desc->color_store)
			};
			SDL_GPUDepthStencilTargetInfo depth = {0};
			if (desc->depth.generation) {
				if (!vrx_sdlgpu_texture_resolve(backend, desc->depth, &depth.texture, NULL))
					return false;
				depth.clear_depth = desc->clear_depth;
				depth.load_op = load_op(desc->depth_load);
				depth.store_op = store_op(desc->depth_store);
				depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
				depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
			}
			pass = SDL_BeginGPURenderPass(commands, &color, 1, desc->depth.generation ? &depth : NULL);
			if (!pass)
				return false;
			break;
		}
		case VRX_CMD_END_RENDER:
			SDL_EndGPURenderPass(pass);
			pass = NULL;
			break;
		case VRX_CMD_BIND_PIPELINE:
			SDL_BindGPUGraphicsPipeline(pass, backend->graphics_pipelines[cmd->value.pipeline].pipeline);
			break;
		case VRX_CMD_BIND_VERTEX: {
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.vertex.buffer, &buffer, NULL))
				return false;
			SDL_GPUBufferBinding binding = {buffer, cmd->value.vertex.offset};
			SDL_BindGPUVertexBuffers(pass, cmd->value.vertex.slot, &binding, 1);
			break;
		}
		case VRX_CMD_BIND_INDEX: {
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.index.buffer, &buffer, NULL))
				return false;
			SDL_GPUBufferBinding binding = {buffer, cmd->value.index.offset};
			SDL_GPUIndexElementSize size = cmd->value.index.size == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT;
			SDL_BindGPUIndexBuffer(pass, &binding, size);
			break;
		}
		case VRX_CMD_BIND_STORAGE:
			if (!vrx_sdlgpu_buffer_resolve(backend, cmd->value.storage.buffer, &buffer, NULL))
				return false;
			if (cmd->value.storage.stage == VRX_STAGE_VERTEX)
				SDL_BindGPUVertexStorageBuffers(pass, cmd->value.storage.slot, &buffer, 1);
			else
				SDL_BindGPUFragmentStorageBuffers(pass, cmd->value.storage.slot, &buffer, 1);
			break;
		case VRX_CMD_BIND_SAMPLER: {
			if (!vrx_sdlgpu_texture_resolve(backend, cmd->value.sampler.texture, &texture, NULL))
				return false;
			SDL_GPUTextureSamplerBinding binding = {texture, backend->samplers[cmd->value.sampler.sampler]};
			if (cmd->value.sampler.stage == VRX_STAGE_VERTEX)
				SDL_BindGPUVertexSamplers(pass, cmd->value.sampler.slot, &binding, 1);
			else
				SDL_BindGPUFragmentSamplers(pass, cmd->value.sampler.slot, &binding, 1);
			break;
		}
		case VRX_CMD_UNIFORM:
			if (cmd->value.uniform.stage == VRX_STAGE_VERTEX)
				SDL_PushGPUVertexUniformData(commands, cmd->value.uniform.slot,
				    list->data + cmd->value.uniform.offset, cmd->value.uniform.size);
			else
				SDL_PushGPUFragmentUniformData(commands, cmd->value.uniform.slot,
				    list->data + cmd->value.uniform.offset, cmd->value.uniform.size);
			break;
		case VRX_CMD_DRAW:
			SDL_DrawGPUPrimitives(pass, cmd->value.draw.count, cmd->value.draw.instances,
			    cmd->value.draw.first, cmd->value.draw.first_instance);
			break;
		case VRX_CMD_DRAW_INDEXED:
			SDL_DrawGPUIndexedPrimitives(pass, cmd->value.draw.count, cmd->value.draw.instances,
			    cmd->value.draw.first, cmd->value.draw.vertex_offset, cmd->value.draw.first_instance);
			break;
		}
	}
	return true;
}

bool vrx_sdlgpu_submit_commands(vrx_sdlgpu_t *backend, const vrx_commands_t *list)
{
	if (!backend || !backend->device || !backend->frame_active || backend->backend_failed ||
	    backend->frame_index >= VRX_FRAMES_IN_FLIGHT)
		return SDL_SetError("Invalid VRX frame");
	bool uses_swapchain;
	if (!validate_commands(backend, list, &uses_swapchain))
		return false;
	vrx_acquired_swapchain_t *swapchains = NULL;
	size_t swapchain_count = 0;
	if (uses_swapchain) {
		size_t swapchain_pass_count = 0;
		for (size_t i = 0; i < list->count; ++i)
			if (list->commands[i].op == VRX_CMD_BEGIN_RENDER && list->commands[i].value.pass.swapchain.generation)
				++swapchain_pass_count;
		if (swapchain_pass_count > SIZE_MAX / sizeof(*swapchains))
			return SDL_SetError("VRX swapchain list too large");
		swapchains = calloc(swapchain_pass_count, sizeof(*swapchains));
		if (!swapchains)
			return SDL_SetError("VRX swapchain list allocation failed");
		for (size_t i = 0; i < list->count; ++i) {
			const vrx_recorded_command_t *cmd = &list->commands[i];
			if (cmd->op != VRX_CMD_BEGIN_RENDER || !cmd->value.pass.swapchain.generation ||
			    find_swapchain(swapchains, swapchain_count, cmd->value.pass.swapchain))
				continue;
			vrx_acquired_swapchain_t *entry = &swapchains[swapchain_count++];
			entry->handle = cmd->value.pass.swapchain;
			if (!vrx_sdlgpu_swapchain_resolve(backend, entry->handle, &entry->window)) {
				free(swapchains);
				return false;
			}
		}
	}
	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(backend->device);
	if (!commands) {
		free(swapchains);
		backend->backend_failed = true;
		return false;
	}
	bool acquired_image = false;
	for (size_t i = 0; i < swapchain_count; ++i) {
		vrx_acquired_swapchain_t *entry = &swapchains[i];
		if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, entry->window, &entry->texture, &entry->width, &entry->height)) {
			char acquire_error[1024];
			SDL_strlcpy(acquire_error, SDL_GetError(), sizeof(acquire_error));
			free(swapchains);
			backend->backend_failed = true;
			if (acquired_image) {
				SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
				if (!fence) {
					char submit_error[1024];
					SDL_strlcpy(submit_error, SDL_GetError(), sizeof(submit_error));
					return SDL_SetError("VRX swapchain acquisition failed: %s; empty submission failed: %s",
					    acquire_error, submit_error);
				}
				SDL_ReleaseGPUFence(backend->device, fence);
			} else if (!SDL_CancelGPUCommandBuffer(commands)) {
				char cancel_error[1024];
				SDL_strlcpy(cancel_error, SDL_GetError(), sizeof(cancel_error));
				return SDL_SetError("VRX swapchain acquisition failed: %s; command cancellation failed: %s",
				    acquire_error, cancel_error);
			}
			return SDL_SetError("VRX swapchain acquisition failed: %s", acquire_error);
		}
		acquired_image |= entry->texture != NULL;
	}
	if (!validate_swapchain_extent(backend, list, swapchains, swapchain_count)) {
		char validation_error[1024];
		SDL_strlcpy(validation_error, SDL_GetError(), sizeof(validation_error));
		free(swapchains);
		SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
		if (!fence) {
			backend->backend_failed = true;
			char submit_error[1024];
			SDL_strlcpy(submit_error, SDL_GetError(), sizeof(submit_error));
			return SDL_SetError("VRX validation failed: %s; empty submission failed: %s", validation_error, submit_error);
		}
		SDL_ReleaseGPUFence(backend->device, fence);
		return SDL_SetError("%s", validation_error);
	}
	uint32_t slot = backend->frame_index;
	SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[slot]);
	backend->ring.mapped_base = NULL;
	backend->frame_active = false;
	bool ok = replay_commands(backend, list, commands, swapchains, swapchain_count);
	free(swapchains);
	char replay_error[1024];
	if (!ok)
		SDL_strlcpy(replay_error, SDL_GetError(), sizeof(replay_error));
	backend->fences[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	if (!backend->fences[slot]) {
		backend->backend_failed = true;
		return false;
	}
	if (!ok) {
		backend->backend_failed = true;
		return SDL_SetError("VRX replay failed: %s", replay_error);
	}
	backend->frame_index = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	return true;
}
