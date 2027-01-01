#pragma once
#include "../../src/rendering/backend/vulkan/internal.h"

/* Use a separate native command buffer to observe submitted bytes. */
static void check_native_bytes(SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, SDL_GPUBuffer *buffer, VkBuffer vk,
vrx_buffer_slice_t slice, const void *expected_bytes)
{
	if (device) {
		SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
		assert(cmd);
		SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
		assert(pass);
		SDL_DownloadFromGPUBuffer(pass, &(SDL_GPUBufferRegion){buffer, slice.byte_offset, slice.byte_size},
		&(SDL_GPUTransferBufferLocation){download, 0});
		SDL_EndGPUCopyPass(pass);
		assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
		const void *data = SDL_MapGPUTransferBuffer(device, download, false);
		assert(data && !memcmp(data, expected_bytes, slice.byte_size));
		SDL_UnmapGPUTransferBuffer(device, download);
	} else {
		test_begin(&images);
		VkMemoryBarrier read = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
		vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &read, 0, NULL, 0, NULL);
		vkCmdCopyBuffer(images.cmd, vk, images.download, 1, &(VkBufferCopy){.srcOffset = slice.byte_offset, .size = slice.byte_size});
		VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
		vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
		test_finish(&images);
		void    *data;
		VkDevice d = images.context.gpu.device;
		assert(vkMapMemory(d, images.memory, 0, VK_WHOLE_SIZE, 0, &data) == VK_SUCCESS);
		assert(!memcmp(expected_bytes, data, slice.byte_size));
		vkUnmapMemory(d, images.memory);
	}
}

static void check_bytes(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, vrx_buffer_slice_t slice, const void *expected_bytes)
{
	void *native = vrx_registry_native(r->backend.resources, slice.buffer);
	check_native_bytes(device, download, device ? native : NULL, device ? VK_NULL_HANDLE : ((vkx_buffer_t *)native)->handle, slice, expected_bytes);
}

static void download_square(SDL_GPUDevice *d, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, uint8_t *dst, unsigned side)
{
	assert(side && side <= SIDE);
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(d);
	assert(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	assert(pass);
	SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = target, .w = side, .h = side, .d = 1},
	&(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
	SDL_EndGPUCopyPass(pass);
	assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(d));
	const uint8_t *pixels = SDL_MapGPUTransferBuffer(d, download, false);
	assert(pixels);
	memcpy(dst, pixels, 4 * side * side);
	SDL_UnmapGPUTransferBuffer(d, download);
}

static inline void download_sdl(SDL_GPUDevice *d, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, uint8_t *dst)
{
	download_square(d, target, download, dst, SIDE);
}
