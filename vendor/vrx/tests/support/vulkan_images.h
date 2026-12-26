#pragma once
#include <vrx/vrx_vulkan.h>
#include <assert.h>

typedef struct {
	VkImage        image;
	VkDeviceMemory memory;
	VkImageView    view;
} test_texture_t;

typedef struct {
	vrx_vulkan_context_t context;
	VkCommandPool        pool;
	VkCommandBuffer      cmd;
	VkQueue              queue;
	VkBuffer             download;
	VkDeviceMemory       memory;
	VkSampler            sampler;
	test_texture_t       red, blue;
} test_images_t;

static VkDeviceMemory test_memory(vrx_vulkan_device_t gpu, VkMemoryRequirements req, VkMemoryPropertyFlags flags)
{
	VkPhysicalDeviceMemoryProperties props;
	vkGetPhysicalDeviceMemoryProperties(gpu.physical, &props);
	for (unsigned i = 0; i < props.memoryTypeCount; ++i) {
		if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) {
			VkDeviceMemory memory;
			assert(vkAllocateMemory(gpu.device, &(VkMemoryAllocateInfo){.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size, .memoryTypeIndex = i}, NULL, &memory) == VK_SUCCESS);
			return memory;
		}
	}
	assert(false);
	return VK_NULL_HANDLE;
}

static void test_begin(test_images_t *t)
{
	assert(vkResetCommandPool(t->context.gpu.device, t->pool, 0) == VK_SUCCESS);
	assert(vkBeginCommandBuffer(t->cmd, &(VkCommandBufferBeginInfo){.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}) == VK_SUCCESS);
}

static void test_finish(test_images_t *t)
{
	assert(vkEndCommandBuffer(t->cmd) == VK_SUCCESS);
	assert(vkQueueSubmit(t->queue, 1, &(VkSubmitInfo){.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &t->cmd}, VK_NULL_HANDLE) == VK_SUCCESS);
	assert(vkQueueWaitIdle(t->queue) == VK_SUCCESS);
}

static test_texture_t test_texture(test_images_t *t, VkClearColorValue color)
{
	test_texture_t    texture;
	VkDevice          d     = t->context.gpu.device;
	VkImageCreateInfo image = {
	.sType       = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
	.imageType   = VK_IMAGE_TYPE_2D,
	.format      = VK_FORMAT_R8G8B8A8_UNORM,
	.extent      = {1, 1, 1},
	.mipLevels   = 1,
	.arrayLayers = 1,
	.samples     = VK_SAMPLE_COUNT_1_BIT,
	.usage       = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
	assert(vkCreateImage(d, &image, NULL, &texture.image) == VK_SUCCESS);
	VkMemoryRequirements req;
	vkGetImageMemoryRequirements(d, texture.image, &req);
	texture.memory = test_memory(t->context.gpu, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	assert(vkBindImageMemory(d, texture.image, texture.memory, 0) == VK_SUCCESS);
	VkImageViewCreateInfo view = {
	.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
	.image            = texture.image,
	.viewType         = VK_IMAGE_VIEW_TYPE_2D,
	.format           = image.format,
	.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
	assert(vkCreateImageView(d, &view, NULL, &texture.view) == VK_SUCCESS);
	VkImageMemoryBarrier barrier = {
	.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
	.image               = texture.image,
	.subresourceRange    = view.subresourceRange,
	.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
	.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
	.newLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
	.dstAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT};
	vkCmdPipelineBarrier(t->cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
	vkCmdClearColorImage(t->cmd, texture.image, barrier.newLayout, &color, 1, &view.subresourceRange);
	barrier.oldLayout     = barrier.newLayout;
	barrier.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
	vkCmdPipelineBarrier(t->cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
	return texture;
}

static void test_images_init(test_images_t *t, vrx_vulkan_context_t context)
{
	t->context = context;
	VkDevice d = context.gpu.device;
	vkGetDeviceQueue(d, context.gpu.family, 0, &t->queue);
	VkCommandPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = context.gpu.family};
	assert(vkCreateCommandPool(d, &pool, NULL, &t->pool) == VK_SUCCESS);
	VkCommandBufferAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = t->pool, .commandBufferCount = 1};
	assert(vkAllocateCommandBuffers(d, &alloc, &t->cmd) == VK_SUCCESS);
	VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = BYTES, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
	assert(vkCreateBuffer(d, &info, NULL, &t->download) == VK_SUCCESS);
	VkMemoryRequirements req;
	vkGetBufferMemoryRequirements(d, t->download, &req);
	t->memory = test_memory(context.gpu, req, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
	assert(vkBindBufferMemory(d, t->download, t->memory, 0) == VK_SUCCESS);
	assert(vkCreateSampler(d, &(VkSamplerCreateInfo){.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}, NULL, &t->sampler) == VK_SUCCESS);
	test_begin(t);
	t->red  = test_texture(t, (VkClearColorValue){{1, 0, 0, 1}});
	t->blue = test_texture(t, (VkClearColorValue){{0, 0, 1, 1}});
	test_finish(t);
}

static void test_download_bytes(test_images_t *t, uint8_t *pixels, size_t bytes)
{
	VkExtent2D extent = t->context.target.extent;
	assert((uint64_t)extent.width * extent.height * 4 == bytes);
	assert(bytes && bytes <= BYTES);
	test_begin(t);
	VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {extent.width, extent.height, 1}};
	vkCmdCopyImageToBuffer(t->cmd, t->context.target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->download, 1, &copy);
	VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(t->cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, NULL, 0, NULL);
	test_finish(t);
	void *mapped;
	assert(vkMapMemory(t->context.gpu.device, t->memory, 0, VK_WHOLE_SIZE, 0, &mapped) == VK_SUCCESS);
	memcpy(pixels, mapped, bytes);
	vkUnmapMemory(t->context.gpu.device, t->memory);
}

static inline void test_download(test_images_t *t, uint8_t *pixels)
{
	test_download_bytes(t, pixels, BYTES);
}

static void test_images_fini(test_images_t *t)
{
	VkDevice d = t->context.gpu.device;
	vkDestroyCommandPool(d, t->pool, NULL);
	vkDestroyBuffer(d, t->download, NULL);
	vkFreeMemory(d, t->memory, NULL);
	vkDestroySampler(d, t->sampler, NULL);
	for (unsigned i = 0; i < 2; ++i) {
		test_texture_t texture = i ? t->blue : t->red;
		vkDestroyImageView(d, texture.view, NULL);
		vkDestroyImage(d, texture.image, NULL);
		vkFreeMemory(d, texture.memory, NULL);
	}
}
