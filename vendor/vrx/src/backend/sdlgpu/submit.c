#include "internal.h"
#include <string.h>
#include <stdlib.h>
#include <SDL3/SDL_timer.h>

#ifndef VRX_BENCH_NO_COMPILER_TIMERS
uint64_t vrx_now_ns(void)
{
	return SDL_GetTicksNS();
}
#endif

static bool material_size(const void *context, uint32_t id, uint32_t *count)
{
	const vrx_t2_sdlgpu_t *backend = context;
	if (!backend->materials || id >= backend->material_count)
		return false;
	const vrx_sdlgpu_material_t *m = backend->materials + id;
	*count                         = m->fragment_sampler_count;
	return !*count || m->fragment_samplers;
}

static vrx_sampler_pair_t pair(const void *context, uint32_t id, uint32_t slot)
{
	const vrx_t2_sdlgpu_t       *backend = context;
	SDL_GPUTextureSamplerBinding binding = backend->materials[id].fragment_samplers[slot];
	return (vrx_sampler_pair_t){binding.texture, binding.sampler};
}

static void *create_buffer(void *device, const vrx_buffer_desc_t *desc)
{
	if (desc->memory == VRX_MEMORY_GPU) {
		/* Native storage includes the last transfer word. Logical bounds stay exact. */
		SDL_GPUBufferCreateInfo info = {.size = desc->byte_size <= UINT32_MAX - 3 ? vrx_transfer_bytes(desc->byte_size) : desc->byte_size};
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
	backend->max_instances_per_draw = UINT32_MAX;
	backend->state                  = state;
	state->device                   = device;
	state->window                   = window;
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

static void complete(vrx_t2_sdlgpu_t *backend, uint32_t slot)
{
	vrx_registry_complete(backend->resources, slot);
	vrx_bindings_t *b = backend->state->bindings;
	if (b) {
		vrx_pool_complete(&b->pipelines, slot);
		vrx_pool_complete(&b->materials, slot);
	}
}

static void end_recording(vrx_t2_sdlgpu_t *backend, bool submitted)
{
	vrx_registry_end(backend->resources, submitted);
	vrx_bindings_t *b = backend->state->bindings;
	if (b) {
		vrx_pool_end(&b->pipelines, backend->state->slot, submitted);
		vrx_pool_end(&b->materials, backend->state->slot, submitted);
	}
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
	complete(backend, slot);
	return true;
}

bool vrx_t2_sdlgpu_begin(vrx_t2_sdlgpu_t *backend)
{
	if (!backend || !backend->state || backend->ring.mapped_base || backend->state->submission_failed || !backend->max_instances_per_draw)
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
	vrx_registry_begin(backend->resources, (vrx_device_t){backend, backend->max_instances_per_draw, material_size, pair});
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
	end_recording(backend, false);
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
		complete(backend, state->slot);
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
		end_recording(backend, false);
		return false;
	}
	SDL_GPUTexture *target = backend->offscreen_target;
	if (!target && !SDL_WaitAndAcquireGPUSwapchainTexture(commands, state->window, &target, NULL, NULL)) {
		SDL_CancelGPUCommandBuffer(commands);
		end_recording(backend, false);
		return false;
	}
	bool ok             = !target || vrx_t2_sdlgpu_replay(backend, commands, target, &frame);
	state->fences[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	/* A partial replay may reference any recorded buffer. A skipped frame
	 * has no GPU references even though SDL still submits an empty buffer. */
	end_recording(backend, target != NULL);
	if (!state->fences[slot]) {
		state->submission_failed = true;
		return false;
	}
	state->slot = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	if (ok)
		backend->cpu_frame_ns = SDL_GetTicksNS() - state->frame_start_ns;
	return ok;
}
