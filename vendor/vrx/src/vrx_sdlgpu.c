#include "vrx/vrx_sdlgpu.h"
#include "vrx_sdlgpu_resource.h"
#include <string.h>

bool vrx_sdlgpu_init(vrx_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame)
{
	if (!backend)
		return SDL_SetError("Invalid VRX backend");
	memset(backend, 0, sizeof(*backend));
	if (!device || !vrx_gring_allocator_init(&backend->ring, bytes_per_frame))
		return SDL_SetError("Invalid VRX device or ring size (must be a nonzero multiple of 256)");
	backend->device = device;
	backend->window = window;
	SDL_GPUTransferBufferCreateInfo info = {
		.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
		.size = bytes_per_frame
	};
	for (size_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		backend->transfers[i] = SDL_CreateGPUTransferBuffer(device, &info);
		if (!backend->transfers[i]) {
			char error[1024];
			SDL_strlcpy(error, SDL_GetError(), sizeof(error));
			vrx_sdlgpu_fini(backend);
			return SDL_SetError("VRX transfer buffer creation failed: %s", error);
		}
	}
	return true;
}

bool vrx_sdlgpu_begin(vrx_sdlgpu_t *backend)
{
	if (!backend || !backend->device || backend->frame_active || backend->backend_failed ||
	    backend->frame_index >= VRX_FRAMES_IN_FLIGHT)
		return SDL_SetError("Invalid VRX frame begin");
	uint32_t slot = backend->frame_index;
	if (backend->fences[slot]) {
		if (!SDL_WaitForGPUFences(backend->device, true, &backend->fences[slot], 1)) {
			backend->backend_failed = true;
			return false;
		}
		SDL_ReleaseGPUFence(backend->device, backend->fences[slot]);
		backend->fences[slot] = NULL;
		vrx_sdlgpu_resources_fence_completed(backend, slot);
	}
	void *mapped = SDL_MapGPUTransferBuffer(backend->device, backend->transfers[slot], false);
	if (!mapped) {
		backend->backend_failed = true;
		return false;
	}
	if (!vrx_gring_begin(&backend->ring, slot, mapped)) {
		SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[slot]);
		backend->backend_failed = true;
		return SDL_SetError("Invalid VRX ring state");
	}
	backend->frame_active = true;
	return true;
}

bool vrx_sdlgpu_abort(vrx_sdlgpu_t *backend)
{
	if (!backend || !backend->device || !backend->frame_active || backend->backend_failed ||
	    backend->frame_index >= VRX_FRAMES_IN_FLIGHT)
		return SDL_SetError("Invalid VRX frame abort");
	SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[backend->frame_index]);
	backend->ring.mapped_base = NULL;
	backend->frame_active = false;
	return true;
}

void vrx_sdlgpu_fini(vrx_sdlgpu_t *backend)
{
	if (!backend || !backend->device)
		return;
	if (backend->frame_active)
		SDL_UnmapGPUTransferBuffer(backend->device, backend->transfers[backend->frame_index]);
	vrx_sdlgpu_resources_fini(backend);
	for (size_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		if (backend->fences[i])
			SDL_ReleaseGPUFence(backend->device, backend->fences[i]);
		if (backend->transfers[i])
			SDL_ReleaseGPUTransferBuffer(backend->device, backend->transfers[i]);
	}
	memset(backend, 0, sizeof(*backend));
}
