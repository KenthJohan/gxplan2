#pragma once

/* Observe the native upload calls independently of compiler counters.
 * The caller resets counts at each measurement boundary. */
static size_t transfers, regions;
void          __real_vkCmdCopyBuffer(VkCommandBuffer, VkBuffer, VkBuffer, uint32_t, const VkBufferCopy *);
void          __wrap_vkCmdCopyBuffer(VkCommandBuffer cmd, VkBuffer src, VkBuffer dst, uint32_t n, const VkBufferCopy *copies)
{
	for (uint32_t i = 0; i < n; ++i)
		transfers += copies[i].size;
	regions += n;
	__real_vkCmdCopyBuffer(cmd, src, dst, n, copies);
}

void __real_SDL_UploadToGPUBuffer(SDL_GPUCopyPass *, const SDL_GPUTransferBufferLocation *, const SDL_GPUBufferRegion *, bool);
void __wrap_SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *src, const SDL_GPUBufferRegion *dst, bool cycle)
{
	transfers += dst->size;
	++regions;
	__real_SDL_UploadToGPUBuffer(pass, src, dst, cycle);
}
