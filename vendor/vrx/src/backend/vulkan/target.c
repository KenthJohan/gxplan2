#include "internal.h"

static bool color_view(vkx_t *s, VkImage image, VkImageView *view)
{
	VkImageViewCreateInfo info = {
	.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
	.image            = image,
	.viewType         = VK_IMAGE_VIEW_TYPE_2D,
	.format           = s->format.format,
	.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
	return VKX(vkCreateImageView(s->device, &info, NULL, view));
}

static bool surface_format(vkx_t *s)
{
	VkPhysicalDevice gpu   = s->context.gpu.physical;
	uint32_t         count = 0;
	if (!VKX(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, s->surface, &count, NULL)))
		return false;
	VkSurfaceFormatKHR *formats = calloc(count, sizeof(*formats));
	if (!formats)
		return SDL_OutOfMemory();
	bool ok    = VKX(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, s->surface, &count, formats));
	bool found = false;
	if (ok)
		for (uint32_t i = 0; i < count; i++) {
			VkSurfaceFormatKHR f = formats[i];
			if (f.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
				continue;
			if (s->format.format != VK_FORMAT_UNDEFINED ? f.format != s->format.format :
			                                              (f.format != VK_FORMAT_B8G8R8A8_UNORM && f.format != VK_FORMAT_R8G8B8A8_UNORM))
				continue;
			s->format = f;
			found     = true;
			break;
		}
	free(formats);
	return ok && (found || SDL_SetError("VRX requires a stable RGBA8 or BGRA8 UNORM surface"));
}

bool vkx_target(vkx_t *s)
{
	if (s->window)
		return surface_format(s);
	vrx_vulkan_target_t *t = &s->context.target;
	s->format.format       = VK_FORMAT_R8G8B8A8_UNORM;
	if (t->extent.width > s->limits.maxFramebufferWidth || t->extent.height > s->limits.maxFramebufferHeight)
		return SDL_SetError("VRX offscreen extent exceeds device limits");
	if (t->image)
		return true;
	s->owns_target          = true;
	VkImageCreateInfo image = {
	.sType       = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
	.imageType   = VK_IMAGE_TYPE_2D,
	.format      = s->format.format,
	.extent      = {t->extent.width, t->extent.height, 1},
	.mipLevels   = 1,
	.arrayLayers = 1,
	.samples     = VK_SAMPLE_COUNT_1_BIT,
	.usage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
	if (!VKX(vkCreateImage(s->device, &image, NULL, &t->image)))
		return false;
	VkMemoryRequirements req;
	vkGetImageMemoryRequirements(s->device, t->image, &req);
	return vkx_memory(s, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &s->target_memory) &&
	       VKX(vkBindImageMemory(s->device, t->image, s->target_memory, 0)) && color_view(s, t->image, &t->view);
}

static void release_chain(vkx_t *s, vkx_chain_t *chain)
{
	if (chain->images)
		for (uint32_t i = 0; i < chain->count; i++) {
			vkDestroyImageView(s->device, chain->images[i].view, NULL);
			vkDestroySemaphore(s->device, chain->images[i].rendered, NULL);
		}
	free(chain->images);
	vkDestroySwapchainKHR(s->device, chain->handle, NULL);
	*chain = (vkx_chain_t){0};
}

void vkx_release_target(vkx_t *s)
{
	if (s->window)
		release_chain(s, &s->chain);
	if (s->owns_target) {
		vkDestroyImageView(s->device, s->context.target.view, NULL);
		vkDestroyImage(s->device, s->context.target.image, NULL);
		vkFreeMemory(s->device, s->target_memory, NULL);
	}
}

static bool chain_images(vkx_t *s, vkx_chain_t *chain)
{
	if (!VKX(vkGetSwapchainImagesKHR(s->device, chain->handle, &chain->count, NULL)))
		return false;
	VkImage *images = calloc(chain->count, sizeof(*images));
	if (!images)
		return SDL_OutOfMemory();
	bool ok = VKX(vkGetSwapchainImagesKHR(s->device, chain->handle, &chain->count, images));
	if (ok) {
		chain->images = calloc(chain->count, sizeof(*chain->images));
		if (!chain->images)
			ok = SDL_OutOfMemory();
	}
	for (uint32_t i = 0; ok && i < chain->count; i++) {
		vkx_image_t *dst = &chain->images[i];
		dst->image       = images[i];
		ok               = color_view(s, dst->image, &dst->view) &&
		     VKX(vkCreateSemaphore(s->device, &(VkSemaphoreCreateInfo){.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}, NULL, &dst->rendered));
	}
	free(images);
	return ok;
}

static uint32_t clamp(uint32_t x, uint32_t min, uint32_t max)
{
	return x < min ? min : x > max ? max :
	                                 x;
}

static bool ensure_chain(vkx_t *s, bool *available)
{
	*available = false;
	int w, h;
	if (!SDL_GetWindowSizeInPixels(s->window, &w, &h))
		return false;
	if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(s->window) & SDL_WINDOW_MINIMIZED))
		return true;
	VkSurfaceCapabilitiesKHR caps;
	if (!VKX(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(s->context.gpu.physical, s->surface, &caps)))
		return false;
	VkExtent2D extent = caps.currentExtent;
	if (extent.width == UINT32_MAX) {
		extent.width  = clamp(w, caps.minImageExtent.width, caps.maxImageExtent.width);
		extent.height = clamp(h, caps.minImageExtent.height, caps.maxImageExtent.height);
	}
	if (!extent.width || !extent.height)
		return true;
	if (s->recreate || extent.width != s->chain.extent.width || extent.height != s->chain.extent.height) {
		if (!surface_format(s) || (s->chain.handle && !vkx_idle(&s->base)))
			return false;
		uint32_t count = caps.minImageCount + 1;
		if (caps.maxImageCount && count > caps.maxImageCount)
			count = caps.maxImageCount;
		VkSwapchainCreateInfoKHR info = {
		.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
		.surface          = s->surface,
		.minImageCount    = count,
		.imageFormat      = s->format.format,
		.imageColorSpace  = s->format.colorSpace,
		.imageExtent      = extent,
		.imageArrayLayers = 1,
		.imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
		.preTransform     = caps.currentTransform,
		.compositeAlpha   = caps.supportedCompositeAlpha & (0u - caps.supportedCompositeAlpha),
		.presentMode      = VK_PRESENT_MODE_FIFO_KHR,
		.clipped          = VK_TRUE,
		.oldSwapchain     = s->chain.handle};
		vkx_chain_t next   = {.extent = extent};
		VkResult    result = vkCreateSwapchainKHR(s->device, &info, NULL, &next.handle);
		/* Passing oldSwapchain retires it even if creation fails. */
		release_chain(s, &s->chain);
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
			return true;
		if (!vkx_check(result, "create swapchain"))
			return false;
		if (!chain_images(s, &next)) {
			release_chain(s, &next);
			return false;
		}
		s->chain    = next;
		s->recreate = false;
	}
	*available = true;
	return true;
}

bool vkx_acquire(vkx_t *s, vkx_slot_t *slot, uint32_t *index, vkx_image_t *target)
{
	if (!s->window) {
		*target = (vkx_image_t){.image = s->context.target.image, .view = s->context.target.view};
		return true;
	}
	bool available;
	if (!ensure_chain(s, &available))
		return false;
	if (!available)
		return true;
	VkResult result = vkAcquireNextImageKHR(s->device, s->chain.handle, UINT64_MAX, slot->acquired, VK_NULL_HANDLE, index);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
		s->recreate = true;
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
			return true;
	} else if (!vkx_check(result, "acquire"))
		return false;
	s->unconsumed_acquire = slot->acquired;
	*target               = s->chain.images[*index];
	return true;
}

bool vkx_present(vkx_t *s, uint32_t index)
{
	VkPresentInfoKHR info = {
	.sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
	.waitSemaphoreCount = 1,
	.pWaitSemaphores    = &s->chain.images[index].rendered,
	.swapchainCount     = 1,
	.pSwapchains        = &s->chain.handle,
	.pImageIndices      = &index};
	s->base.presentation_pending = true;
	VkResult result              = vkQueuePresentKHR(s->queue, &info);
	if (result == VK_SUCCESS)
		return true;
	s->recreate = true;
	return result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR || vkx_check(result, "present");
}
