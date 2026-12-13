#include "vrx_sdlgpu_resource.h"
#include <stdlib.h>
#include <string.h>

typedef enum {
	VRX_RESOURCE_BUFFER,
	VRX_RESOURCE_TEXTURE,
	VRX_RESOURCE_SWAPCHAIN
} vrx_resource_kind_t;

typedef struct {
	void *object;
	union {
		vrx_buffer_desc_t buffer;
		vrx_texture_desc_t texture;
	} desc;
	uint64_t generation;
	uint32_t pending_fences;
	vrx_resource_kind_t kind;
	bool active;
	bool owned;
} vrx_sdlgpu_resource_t;

struct vrx_sdlgpu_resources {
	vrx_sdlgpu_resource_t *slots;
	size_t capacity;
};

static atomic_uint_fast64_t next_generation = 1;

static bool resource_generation(uint64_t *generation)
{
	uint_fast64_t next = atomic_load_explicit(&next_generation, memory_order_relaxed);
	do {
		if (next == UINT64_MAX)
			return SDL_SetError("VRX resource generations exhausted");
	} while (!atomic_compare_exchange_weak_explicit(&next_generation, &next, next + 1,
	    memory_order_relaxed, memory_order_relaxed));
	*generation = next;
	return true;
}

static bool resource_backend_valid(vrx_sdlgpu_t *backend)
{
	if (!backend || !backend->device || backend->frame_active || backend->backend_failed)
		return SDL_SetError("VRX resources require an initialized, inactive backend");
	return true;
}

static bool buffer_desc_valid(const vrx_buffer_desc_t *desc)
{
	const uint32_t allowed = VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX | VRX_BUFFER_GRAPHICS_STORAGE;
	return desc && desc->size && desc->usage && !(desc->usage & ~allowed) &&
	    (desc->usage & (VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX)) != (VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX);
}

static bool texture_desc_valid(const vrx_texture_desc_t *desc)
{
	const uint32_t allowed = VRX_TEXTURE_SAMPLED | VRX_TEXTURE_COLOR_TARGET | VRX_TEXTURE_DEPTH_TARGET;
	if (!desc || !desc->width || !desc->height || !desc->usage || (desc->usage & ~allowed))
		return false;
	switch (desc->format) {
	case VRX_TEXTURE_RGBA8_UNORM:
	case VRX_TEXTURE_BGRA8_UNORM:
		return !(desc->usage & VRX_TEXTURE_DEPTH_TARGET);
	case VRX_TEXTURE_D32_FLOAT:
		return (desc->usage & VRX_TEXTURE_DEPTH_TARGET) && !(desc->usage & VRX_TEXTURE_COLOR_TARGET);
	default:
		return false;
	}
}

static vrx_sdlgpu_resource_t *resource_alloc(vrx_sdlgpu_t *backend, uint32_t *index)
{
	if (!backend->resources) {
		backend->resources = calloc(1, sizeof(*backend->resources));
		if (!backend->resources) {
			SDL_SetError("VRX resource table allocation failed");
			return NULL;
		}
	}
	vrx_sdlgpu_resources_t *table = backend->resources;
	for (size_t i = 0; i < table->capacity; ++i) {
		vrx_sdlgpu_resource_t *resource = &table->slots[i];
		if (!resource->object) {
			if (!resource_generation(&resource->generation))
				return NULL;
			*index = (uint32_t)i;
			return resource;
		}
	}
	size_t old_capacity = table->capacity;
	size_t capacity = old_capacity ? old_capacity * 2 : 16;
	if (capacity > UINT32_MAX || capacity < old_capacity || capacity > SIZE_MAX / sizeof(*table->slots)) {
		SDL_SetError("VRX resource table capacity exhausted");
		return NULL;
	}
	vrx_sdlgpu_resource_t *slots = realloc(table->slots, capacity * sizeof(*slots));
	if (!slots) {
		SDL_SetError("VRX resource table allocation failed");
		return NULL;
	}
	memset(slots + old_capacity, 0, (capacity - old_capacity) * sizeof(*slots));
	table->slots = slots;
	table->capacity = capacity;
	*index = (uint32_t)old_capacity;
	if (!resource_generation(&slots[old_capacity].generation))
		return NULL;
	return &slots[old_capacity];
}

static void resource_release(vrx_sdlgpu_t *backend, vrx_sdlgpu_resource_t *resource)
{
	if (resource->owned) {
		if (resource->kind == VRX_RESOURCE_BUFFER)
			SDL_ReleaseGPUBuffer(backend->device, resource->object);
		else
			SDL_ReleaseGPUTexture(backend->device, resource->object);
	}
	resource->object = NULL;
	resource->pending_fences = 0;
	resource->owned = false;
}

static vrx_sdlgpu_resource_t *resource_find(vrx_sdlgpu_t *backend,
    uint32_t slot, uint64_t generation, vrx_resource_kind_t kind)
{
	if (!generation || !backend->resources || slot >= backend->resources->capacity)
		return NULL;
	vrx_sdlgpu_resource_t *resource = &backend->resources->slots[slot];
	if (!resource->active || resource->generation != generation || resource->kind != kind)
		return NULL;
	return resource;
}

bool vrx_sdlgpu_buffer_resolve(vrx_sdlgpu_t *backend, vrx_buffer_handle_t handle,
    SDL_GPUBuffer **buffer, vrx_buffer_desc_t *desc)
{
	vrx_sdlgpu_resource_t *resource = resource_find(backend, handle.slot, handle.generation, VRX_RESOURCE_BUFFER);
	if (!resource)
		return SDL_SetError("Invalid VRX buffer handle");
	if (buffer)
		*buffer = resource->object;
	if (desc)
		*desc = resource->desc.buffer;
	return true;
}

bool vrx_sdlgpu_texture_resolve(vrx_sdlgpu_t *backend, vrx_texture_handle_t handle,
    SDL_GPUTexture **texture, vrx_texture_desc_t *desc)
{
	vrx_sdlgpu_resource_t *resource = resource_find(backend, handle.slot, handle.generation, VRX_RESOURCE_TEXTURE);
	if (!resource)
		return SDL_SetError("Invalid VRX texture handle");
	if (texture)
		*texture = resource->object;
	if (desc)
		*desc = resource->desc.texture;
	return true;
}

bool vrx_sdlgpu_swapchain_resolve(vrx_sdlgpu_t *backend, vrx_swapchain_handle_t handle, SDL_Window **window)
{
	vrx_sdlgpu_resource_t *resource = resource_find(backend, handle.slot, handle.generation, VRX_RESOURCE_SWAPCHAIN);
	if (!resource)
		return SDL_SetError("Invalid VRX swapchain handle");
	if (window)
		*window = resource->object;
	return true;
}

static void resource_retire(vrx_sdlgpu_t *backend, vrx_sdlgpu_resource_t *resource)
{
	resource->active = false;
	for (uint32_t i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
		if (backend->fences[i])
			resource->pending_fences |= 1u << i;
	if (!resource->pending_fences)
		resource_release(backend, resource);
}

void vrx_sdlgpu_resources_fence_completed(vrx_sdlgpu_t *backend, uint32_t slot)
{
	if (!backend->resources)
		return;
	for (size_t i = 0; i < backend->resources->capacity; ++i) {
		vrx_sdlgpu_resource_t *resource = &backend->resources->slots[i];
		if (!resource->active && resource->object && resource->pending_fences) {
			resource->pending_fences &= ~(1u << slot);
			if (!resource->pending_fences)
				resource_release(backend, resource);
		}
	}
}

void vrx_sdlgpu_resources_fini(vrx_sdlgpu_t *backend)
{
	if (!backend->resources)
		return;
	for (size_t i = 0; i < backend->resources->capacity; ++i) {
		vrx_sdlgpu_resource_t *resource = &backend->resources->slots[i];
		if (resource->object)
			resource_release(backend, resource);
	}
	free(backend->resources->slots);
	free(backend->resources);
	backend->resources = NULL;
}

static bool buffer_store(vrx_sdlgpu_t *backend, SDL_GPUBuffer *buffer,
    const vrx_buffer_desc_t *desc, bool owned, vrx_buffer_handle_t *handle)
{
	uint32_t slot;
	vrx_sdlgpu_resource_t *resource = resource_alloc(backend, &slot);
	if (!resource)
		return false;
	resource->object = buffer;
	resource->desc.buffer = *desc;
	resource->kind = VRX_RESOURCE_BUFFER;
	resource->active = true;
	resource->owned = owned;
	*handle = (vrx_buffer_handle_t){slot, resource->generation};
	return true;
}

bool vrx_sdlgpu_buffer_create(vrx_sdlgpu_t *backend, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *handle)
{
	if (!resource_backend_valid(backend))
		return false;
	if (!buffer_desc_valid(desc) || !handle)
		return SDL_SetError("Invalid VRX buffer description");
	SDL_GPUBufferUsageFlags usage = 0;
	if (desc->usage & VRX_BUFFER_VERTEX)
		usage |= SDL_GPU_BUFFERUSAGE_VERTEX;
	if (desc->usage & VRX_BUFFER_INDEX)
		usage |= SDL_GPU_BUFFERUSAGE_INDEX;
	if (desc->usage & VRX_BUFFER_GRAPHICS_STORAGE)
		usage |= SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
	SDL_GPUBufferCreateInfo info = {.size = desc->size, .usage = usage};
	SDL_GPUBuffer *buffer = SDL_CreateGPUBuffer(backend->device, &info);
	if (!buffer) {
		backend->backend_failed = true;
		return false;
	}
	if (!buffer_store(backend, buffer, desc, true, handle)) {
		char error[1024];
		SDL_strlcpy(error, SDL_GetError(), sizeof(error));
		SDL_ReleaseGPUBuffer(backend->device, buffer);
		return SDL_SetError("%s", error);
	}
	return true;
}

bool vrx_sdlgpu_buffer_import(vrx_sdlgpu_t *backend, SDL_GPUBuffer *buffer, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *handle)
{
	if (!resource_backend_valid(backend))
		return false;
	if (!buffer || !buffer_desc_valid(desc) || !handle)
		return SDL_SetError("Invalid VRX buffer import");
	return buffer_store(backend, buffer, desc, false, handle);
}

static bool texture_store(vrx_sdlgpu_t *backend, SDL_GPUTexture *texture,
    const vrx_texture_desc_t *desc, bool owned, vrx_texture_handle_t *handle)
{
	uint32_t slot;
	vrx_sdlgpu_resource_t *resource = resource_alloc(backend, &slot);
	if (!resource)
		return false;
	resource->object = texture;
	resource->desc.texture = *desc;
	resource->kind = VRX_RESOURCE_TEXTURE;
	resource->active = true;
	resource->owned = owned;
	*handle = (vrx_texture_handle_t){slot, resource->generation};
	return true;
}

bool vrx_sdlgpu_texture_create(vrx_sdlgpu_t *backend, const vrx_texture_desc_t *desc, vrx_texture_handle_t *handle)
{
	if (!resource_backend_valid(backend))
		return false;
	if (!texture_desc_valid(desc) || !handle)
		return SDL_SetError("Invalid VRX texture description");
	SDL_GPUTextureFormat formats[] = {
		SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
		SDL_GPU_TEXTUREFORMAT_D32_FLOAT
	};
	SDL_GPUTextureUsageFlags usage = 0;
	if (desc->usage & VRX_TEXTURE_SAMPLED)
		usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER;
	if (desc->usage & VRX_TEXTURE_COLOR_TARGET)
		usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
	if (desc->usage & VRX_TEXTURE_DEPTH_TARGET)
		usage |= SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
	SDL_GPUTextureCreateInfo info = {
		.type = SDL_GPU_TEXTURETYPE_2D,
		.format = formats[desc->format],
		.usage = usage,
		.width = desc->width,
		.height = desc->height,
		.layer_count_or_depth = 1,
		.num_levels = 1,
		.sample_count = SDL_GPU_SAMPLECOUNT_1
	};
	SDL_GPUTexture *texture = SDL_CreateGPUTexture(backend->device, &info);
	if (!texture) {
		backend->backend_failed = true;
		return false;
	}
	if (!texture_store(backend, texture, desc, true, handle)) {
		char error[1024];
		SDL_strlcpy(error, SDL_GetError(), sizeof(error));
		SDL_ReleaseGPUTexture(backend->device, texture);
		return SDL_SetError("%s", error);
	}
	return true;
}

bool vrx_sdlgpu_texture_import(vrx_sdlgpu_t *backend, SDL_GPUTexture *texture, const vrx_texture_desc_t *desc, vrx_texture_handle_t *handle)
{
	if (!resource_backend_valid(backend))
		return false;
	if (!texture || !texture_desc_valid(desc) || !handle)
		return SDL_SetError("Invalid VRX texture import");
	return texture_store(backend, texture, desc, false, handle);
}

bool vrx_sdlgpu_buffer_destroy(vrx_sdlgpu_t *backend, vrx_buffer_handle_t handle)
{
	if (!resource_backend_valid(backend))
		return false;
	vrx_sdlgpu_resource_t *resource = resource_find(backend, handle.slot, handle.generation, VRX_RESOURCE_BUFFER);
	if (!resource)
		return SDL_SetError("Invalid VRX buffer handle");
	resource_retire(backend, resource);
	return true;
}

bool vrx_sdlgpu_texture_destroy(vrx_sdlgpu_t *backend, vrx_texture_handle_t handle)
{
	if (!resource_backend_valid(backend))
		return false;
	vrx_sdlgpu_resource_t *resource = resource_find(backend, handle.slot, handle.generation, VRX_RESOURCE_TEXTURE);
	if (!resource)
		return SDL_SetError("Invalid VRX texture handle");
	resource_retire(backend, resource);
	return true;
}

bool vrx_sdlgpu_swapchain_register(vrx_sdlgpu_t *backend, SDL_Window *window, vrx_swapchain_handle_t *handle)
{
	if (!resource_backend_valid(backend))
		return false;
	if (!window || !handle)
		return SDL_SetError("Invalid VRX swapchain registration");
	if (backend->resources) {
		for (size_t i = 0; i < backend->resources->capacity; ++i) {
			vrx_sdlgpu_resource_t *resource = &backend->resources->slots[i];
			if (resource->active && resource->kind == VRX_RESOURCE_SWAPCHAIN && resource->object == window)
				return SDL_SetError("VRX window is already registered");
		}
	}
	uint32_t slot;
	vrx_sdlgpu_resource_t *resource = resource_alloc(backend, &slot);
	if (!resource)
		return false;
	resource->object = window;
	resource->kind = VRX_RESOURCE_SWAPCHAIN;
	resource->active = true;
	resource->owned = false;
	*handle = (vrx_swapchain_handle_t){slot, resource->generation};
	return true;
}

bool vrx_sdlgpu_swapchain_unregister(vrx_sdlgpu_t *backend, vrx_swapchain_handle_t handle)
{
	if (!resource_backend_valid(backend))
		return false;
	vrx_sdlgpu_resource_t *resource = resource_find(backend, handle.slot, handle.generation, VRX_RESOURCE_SWAPCHAIN);
	if (!resource)
		return SDL_SetError("Invalid VRX swapchain handle");
	resource_retire(backend, resource);
	return true;
}
