#pragma once

// Use the enclosing stage's clock. Only frame begin owns slot waits.
static uint64_t                         slot_wait;
extern uint64_t                         peak_device_bytes(void);
extern uint64_t                         retained_device_bytes(void);
extern __typeof__(SDL_WaitForGPUFences) __real_SDL_WaitForGPUFences;
extern __typeof__(vkWaitForFences)      __real_vkWaitForFences;

bool __wrap_SDL_WaitForGPUFences(SDL_GPUDevice *d, bool all, SDL_GPUFence *const *fences, Uint32 count)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_SDL_WaitForGPUFences(d, all, fences, count);
	slot_wait += SDL_GetTicksNS() - start;
	return ok;
}

VkResult __wrap_vkWaitForFences(VkDevice d, uint32_t count, const VkFence *fences, VkBool32 all, uint64_t timeout)
{
	uint64_t start  = SDL_GetTicksNS();
	VkResult result = __real_vkWaitForFences(d, count, fences, all, timeout);
	slot_wait += SDL_GetTicksNS() - start;
	return result;
}

// The compiler reserves one dense suffix, even across physical draws.
static vrx_buffer_slice_t record_slice(vrx_renderer_t *renderer)
{
	vrx_upload_stats_t uploads = renderer->commands.stats.uploads;
	vrx_buffer_slice_t span    = {0};
	for (unsigned i = 0; i < uploads.tables; i++) {
		vrx_version_t v;
		assert(vrx_renderer_upload_version(renderer, uploads.reservations + i, 1, &v));
		vrx_buffer_slice_t one = v.extent.buffer;
		if (!i)
			span = one;
		else {
			assert(one.buffer.id == span.buffer.id && one.byte_offset == span.byte_offset + span.byte_size);
			span.byte_size += one.byte_size;
		}
	}
	assert(span.byte_size == uploads.table_bytes);
	return span;
}
