#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <string.h>

static int tokens[16];
static unsigned buffer_creates, texture_creates, buffer_releases, texture_releases;
static bool fail_buffer_create, fail_texture_create;
static alignas(256) unsigned char staging[256];

SDL_GPUBuffer *SDLCALL SDL_CreateGPUBuffer(SDL_GPUDevice *device, const SDL_GPUBufferCreateInfo *info)
{
	assert(device && info->size == 64 && info->usage == SDL_GPU_BUFFERUSAGE_VERTEX);
	if (fail_buffer_create) {
		SDL_SetError("buffer create failed");
		return NULL;
	}
	return (SDL_GPUBuffer *)&tokens[buffer_creates++];
}

SDL_GPUTexture *SDLCALL SDL_CreateGPUTexture(SDL_GPUDevice *device, const SDL_GPUTextureCreateInfo *info)
{
	assert(device && info->width == 32 && info->height == 16 &&
	    info->format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM &&
	    info->usage == SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
	if (fail_texture_create) {
		SDL_SetError("texture create failed");
		return NULL;
	}
	return (SDL_GPUTexture *)&tokens[8 + texture_creates++];
}

void SDLCALL SDL_ReleaseGPUBuffer(SDL_GPUDevice *device, SDL_GPUBuffer *buffer)
{
	assert(device && buffer == (SDL_GPUBuffer *)&tokens[0]);
	++buffer_releases;
}

void SDLCALL SDL_ReleaseGPUTexture(SDL_GPUDevice *device, SDL_GPUTexture *texture)
{
	assert(device && texture == (SDL_GPUTexture *)&tokens[8]);
	++texture_releases;
}

bool SDLCALL SDL_WaitForGPUFences(SDL_GPUDevice *device, bool wait_all,
SDL_GPUFence *const *fences, Uint32 count)
{
	assert(device && wait_all && fences && fences[0] && count == 1);
	return true;
}

void SDLCALL SDL_ReleaseGPUFence(SDL_GPUDevice *device, SDL_GPUFence *fence)
{
	assert(device && fence);
}

void *SDLCALL SDL_MapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer, bool cycle)
{
	assert(device && transfer && !cycle);
	return staging;
}

void SDLCALL SDL_UnmapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer);
}

void SDLCALL SDL_ReleaseGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer);
}

int main(void)
{
	vrx_sdlgpu_t backend = {0};
	backend.device = (SDL_GPUDevice *)&tokens[15];
	backend.transfers[0] = (SDL_GPUTransferBuffer *)&tokens[10];
	backend.transfers[1] = (SDL_GPUTransferBuffer *)&tokens[11];
	assert(vrx_gring_allocator_init(&backend.ring, sizeof(staging)));

	vrx_buffer_desc_t buffer_desc = {64, VRX_BUFFER_VERTEX};
	vrx_texture_desc_t texture_desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET};
	vrx_buffer_handle_t buffer, imported_buffer;
	vrx_texture_handle_t texture, imported_texture;
	assert(vrx_sdlgpu_buffer_create(&backend, &buffer_desc, &buffer));
	assert(vrx_sdlgpu_texture_create(&backend, &texture_desc, &texture));
	assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[2], &buffer_desc, &imported_buffer));
	assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[9], &texture_desc, &imported_texture));
	assert(buffer.generation && texture.generation && buffer.generation != texture.generation);

	vrx_sdlgpu_t other = {0};
	other.device = backend.device;
	vrx_buffer_handle_t other_buffer;
	assert(vrx_sdlgpu_buffer_import(&other, (SDL_GPUBuffer *)&tokens[2], &buffer_desc, &other_buffer));
	assert(!vrx_sdlgpu_buffer_destroy(&other, buffer));
	assert(vrx_sdlgpu_buffer_destroy(&other, other_buffer));
	vrx_swapchain_handle_t window_handle, other_window, reused_window;
	SDL_Window *window = (SDL_Window *)&tokens[3];
	assert(vrx_sdlgpu_swapchain_register(&backend, window, &window_handle));
	assert(!vrx_sdlgpu_swapchain_register(&backend, window, &reused_window));
	assert(vrx_sdlgpu_swapchain_register(&other, window, &other_window));
	assert(!vrx_sdlgpu_swapchain_unregister(&other, window_handle));
	assert(vrx_sdlgpu_swapchain_unregister(&other, other_window));
	assert(vrx_sdlgpu_swapchain_unregister(&backend, window_handle));
	assert(!vrx_sdlgpu_swapchain_unregister(&backend, window_handle));
	assert(vrx_sdlgpu_swapchain_register(&backend, window, &reused_window));
	assert(reused_window.slot == window_handle.slot && reused_window.generation != window_handle.generation);
	assert(!vrx_sdlgpu_swapchain_unregister(&backend, window_handle));
	assert(vrx_sdlgpu_swapchain_unregister(&backend, reused_window));
	vrx_sdlgpu_fini(&other);

	backend.fences[0] = (SDL_GPUFence *)&tokens[12];
	backend.fences[1] = (SDL_GPUFence *)&tokens[13];
	assert(vrx_sdlgpu_buffer_destroy(&backend, buffer));
	assert(vrx_sdlgpu_texture_destroy(&backend, texture));
	assert(vrx_sdlgpu_buffer_destroy(&backend, imported_buffer));
	assert(vrx_sdlgpu_texture_destroy(&backend, imported_texture));
	assert(!vrx_sdlgpu_buffer_destroy(&backend, buffer));
	assert(!vrx_sdlgpu_texture_destroy(&backend, texture));
	assert(buffer_releases == 0 && texture_releases == 0);

	assert(vrx_sdlgpu_begin(&backend));
	assert(buffer_releases == 0 && texture_releases == 0);
	assert(!vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[2], &buffer_desc, &imported_buffer));
	SDL_UnmapGPUTransferBuffer(backend.device, backend.transfers[0]);
	backend.frame_active = false;
	backend.ring.mapped_base = NULL;
	backend.frame_index = 1;
	assert(vrx_sdlgpu_begin(&backend));
	assert(buffer_releases == 1 && texture_releases == 1);
	SDL_UnmapGPUTransferBuffer(backend.device, backend.transfers[1]);
	backend.frame_active = false;
	backend.ring.mapped_base = NULL;

	vrx_buffer_handle_t reused;
	assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[2], &buffer_desc, &reused));
	assert(reused.slot == buffer.slot && reused.generation != buffer.generation);
	assert(!vrx_sdlgpu_buffer_destroy(&backend, buffer));
	assert(vrx_sdlgpu_buffer_destroy(&backend, reused));
	assert(buffer_releases == 1 && texture_releases == 1);

	vrx_buffer_desc_t invalid_buffer = {64, VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX};
	vrx_texture_desc_t invalid_texture = {32, 16, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_COLOR_TARGET};
	assert(!vrx_sdlgpu_buffer_create(&backend, &invalid_buffer, &reused));
	assert(!vrx_sdlgpu_texture_create(&backend, &invalid_texture, &texture));
	assert(!backend.backend_failed);
	vrx_sdlgpu_fini(&backend);
	assert(buffer_releases == 1 && texture_releases == 1);
	backend.device = (SDL_GPUDevice *)&tokens[15];
	fail_buffer_create = true;
	assert(!vrx_sdlgpu_buffer_create(&backend, &buffer_desc, &buffer));
	assert(backend.backend_failed && strstr(SDL_GetError(), "buffer create failed"));
	assert(!vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[2], &buffer_desc, &reused));
	vrx_sdlgpu_fini(&backend);
	backend.device = (SDL_GPUDevice *)&tokens[15];
	fail_texture_create = true;
	assert(!vrx_sdlgpu_texture_create(&backend, &texture_desc, &texture));
	assert(backend.backend_failed && strstr(SDL_GetError(), "texture create failed"));
	assert(!vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[9], &texture_desc, &imported_texture));
	vrx_sdlgpu_fini(&backend);
	return 0;
}
