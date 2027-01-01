#include "internal.h"
#include <SDL3/SDL_vulkan.h>
#include "../../resources/transient.h"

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

void vkx_destroy_color(void *context, void *native)
{
	vkx_t       *s = context;
	vkx_color_t *c = native;
	vkDestroyImageView(s->device, c->target.view, NULL);
	vkDestroyImage(s->device, c->target.image, NULL);
	if (!c->alias)
		vkFreeMemory(s->device, c->memory, NULL);
	free(c);
}

static VkImageCreateInfo color_info(vkx_t *s, VkExtent2D extent)
{
	return (VkImageCreateInfo){
	.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = s->format.format, .extent = {extent.width, extent.height, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
}

/* The owner and every alias use identical create info on the same
 * device. Offset zero satisfies their identical memory requirements. */
static vkx_color_t *color(vkx_t *s, VkExtent2D extent, const vkx_color_t *owner)
{
	vkx_color_t *c = calloc(1, sizeof(*c));
	if (!c)
		return NULL;
	c->extent              = extent;
	c->alias               = owner != NULL;
	VkImageCreateInfo info = color_info(s, extent);
	info.flags             = VK_IMAGE_CREATE_ALIAS_BIT;
	if (!VKX(vkCreateImage(s->device, &info, NULL, &c->target.image)))
		goto fail;
	VkMemoryDedicatedRequirements  dedicated = {.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
	VkMemoryRequirements2          req       = {.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, .pNext = &dedicated};
	VkImageMemoryRequirementsInfo2 input     = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = c->target.image};
	vkGetImageMemoryRequirements2(s->device, &input, &req);
	if (dedicated.requiresDedicatedAllocation) {
		SDL_SetError("VRX transient image requires dedicated allocation");
		goto fail;
	}
	if (owner)
		c->memory = owner->memory;
	else if (!vkx_memory(s, req.memoryRequirements, VKX_DEVICE, 0, &c->memory))
		goto fail;
	if (!VKX(vkBindImageMemory(s->device, c->target.image, c->memory, 0)) || !color_view(s, c->target.image, &c->target.view))
		goto fail;
	return c;
fail:
	vkx_destroy_color(s, c);
	return NULL;
}

void *vkx_create_color(void *context, uint32_t width, uint32_t height, bool bgra)
{
	vkx_t *s = context;
	if (s->format.format != (bgra ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM) ||
	    width > s->limits.maxFramebufferWidth || height > s->limits.maxFramebufferHeight ||
	    width > s->limits.maxImageDimension2D || height > s->limits.maxImageDimension2D) {
		SDL_SetError("Unsupported VRX transient color format or extent");
		return NULL;
	}
	return color(s, (VkExtent2D){width, height}, NULL);
}

void *vkx_alias_color(void *context, void *native)
{
	const vkx_color_t *owner = native;
	return color(context, owner->extent, owner);
}

vrx_vulkan_output_t vrx_vulkan_output(vrx_output_t key)
{
	const vrx_transient_binding_t *b = vrx_transient_output(key);
	if (!b || vrx_registry_ops(key.resources)->create_color != vkx_create_color)
		return (vrx_vulkan_output_t){0};
	if (b->storage.height)
		return (vrx_vulkan_output_t){.image = ((vkx_color_t *)b->native)->target.image};
	return (vrx_vulkan_output_t){.buffer = ((vkx_buffer_t *)b->native)->handle};
}

static bool surface_format(vkx_t *s, const vkx_window_t *window)
{
	VkPhysicalDevice gpu   = s->context.gpu.physical;
	uint32_t         count = 0;
	if (!VKX(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, window->surface, &count, NULL)))
		return false;
	VkSurfaceFormatKHR *formats = calloc(count, sizeof(*formats));
	if (!formats)
		return SDL_OutOfMemory();
	bool ok    = VKX(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, window->surface, &count, formats));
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

static bool prepare_window(vkx_t *s, vkx_window_t *window)
{
	if (!surface_format(s, window))
		return false;
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
		if (!VKX(vkCreateSemaphore(s->device, &(VkSemaphoreCreateInfo){.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}, NULL, &window->acquired[i])))
			return false;
	return true;
}

bool vkx_target(vkx_t *s)
{
	if (s->windows[0].window)
		return prepare_window(s, &s->windows[0]);
	vrx_vulkan_target_t *t = &s->context.target;
	s->format.format       = VK_FORMAT_R8G8B8A8_UNORM;
	if (t->extent.width > s->limits.maxFramebufferWidth || t->extent.height > s->limits.maxFramebufferHeight)
		return SDL_SetError("VRX offscreen extent exceeds device limits");
	if (t->image)
		return true;
	s->owns_target          = true;
	VkImageCreateInfo image = color_info(s, t->extent);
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

void vkx_release_window(vrx_backend_state_t *base, uint32_t i)
{
	vkx_t        *s      = (vkx_t *)base;
	vkx_window_t *window = s->windows + i;
	if (s->device) {
		release_chain(s, &window->chain);
		for (unsigned slot = 0; slot < VRX_FRAMES_IN_FLIGHT; ++slot)
			vkDestroySemaphore(s->device, window->acquired[slot], NULL);
	}
	SDL_Vulkan_DestroySurface(s->instance, window->surface, NULL);
	*window = (vkx_window_t){0};
}

bool vrx_vulkan_register_window(vrx_renderer_t *r, SDL_Window *native, vrx_target_handle_t *out)
{
	if (r->backend.state->ops != &vkx_ops || !native || !(SDL_GetWindowFlags(native) & SDL_WINDOW_VULKAN))
		return SDL_SetError("Expected VRX Vulkan renderer and Vulkan window");
	vkx_t *s = (vkx_t *)r->backend.state;
	for (unsigned i = 0; i < VRX_MAX_WINDOW_TARGETS; ++i)
		if (s->windows[i].window == native)
			return SDL_SetError("VRX window already registered");
	vrx_target_handle_t h = vrx_window_identity(r, out);
	if (!h.id)
		return false;
	unsigned      i      = vrx_binding_slot(h.id);
	vkx_window_t *window = s->windows + i;
	if (!SDL_Vulkan_CreateSurface(native, s->instance, NULL, &window->surface))
		return false;
	VkBool32 supported;
	bool     ok = VKX(vkGetPhysicalDeviceSurfaceSupportKHR(s->context.gpu.physical, s->context.gpu.family, window->surface, &supported));
	if (ok && !supported)
		ok = SDL_SetError("VRX queue cannot present this window");
	if (!ok || !prepare_window(s, window)) {
		vkx_release_window(&s->base, i);
		return false;
	}
	window->window         = native;
	r->bindings.windows[i] = *out = h;
	return true;
}

void vkx_release_target(vkx_t *s)
{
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

static bool ensure_chain(vkx_t *s, vkx_window_t *window, bool *available)
{
	*available = false;
	int w, h;
	if (!SDL_GetWindowSizeInPixels(window->window, &w, &h))
		return false;
	if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window->window) & SDL_WINDOW_MINIMIZED))
		return true;
	VkSurfaceCapabilitiesKHR caps;
	if (!VKX(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(s->context.gpu.physical, window->surface, &caps)))
		return false;
	VkExtent2D extent = caps.currentExtent;
	if (extent.width == UINT32_MAX) {
		extent.width  = clamp(w, caps.minImageExtent.width, caps.maxImageExtent.width);
		extent.height = clamp(h, caps.minImageExtent.height, caps.maxImageExtent.height);
	}
	if (!extent.width || !extent.height)
		return true;
	if (window->recreate || extent.width != window->chain.extent.width || extent.height != window->chain.extent.height) {
		/* Drain previous presentations without consuming earlier windows'
		 * acquire semaphores in the current submission. */
		if (!surface_format(s, window) || (window->chain.handle && !VKX(vkQueueWaitIdle(s->queue))))
			return false;
		uint32_t count = caps.minImageCount + 1;
		if (caps.maxImageCount && count > caps.maxImageCount)
			count = caps.maxImageCount;
		VkSwapchainCreateInfoKHR info = {
		.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
		.surface          = window->surface,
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
		.oldSwapchain     = window->chain.handle};
		vkx_chain_t next   = {.extent = extent};
		VkResult    result = vkCreateSwapchainKHR(s->device, &info, NULL, &next.handle);
		/* Passing oldSwapchain retires it even if creation fails. */
		release_chain(s, &window->chain);
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
			return true;
		if (!vkx_check(result, "create swapchain"))
			return false;
		if (!chain_images(s, &next)) {
			release_chain(s, &next);
			return false;
		}
		window->chain    = next;
		window->recreate = false;
	}
	*available = true;
	return true;
}

bool vkx_acquire(vkx_t *s, vkx_window_t *window, uint32_t slot, uint32_t *index, vkx_image_t *target)
{
	if (!s->base.caps.presentation) {
		*target = (vkx_image_t){.image = s->context.target.image, .view = s->context.target.view};
		return true;
	}
	bool available;
	if (!ensure_chain(s, window, &available))
		return false;
	if (!available)
		return true;
	VkResult result = vkAcquireNextImageKHR(s->device, window->chain.handle, UINT64_MAX, window->acquired[slot], VK_NULL_HANDLE, index);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
		window->recreate = true;
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
			return true;
	} else if (!vkx_check(result, "acquire"))
		return false;
	s->unconsumed[s->unconsumed_count++] = window->acquired[slot];
	*target                              = window->chain.images[*index];
	return true;
}

bool vkx_present(vkx_t *s, vkx_window_t *window, uint32_t index)
{
	VkPresentInfoKHR info = {
	.sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
	.waitSemaphoreCount = 1,
	.pWaitSemaphores    = &window->chain.images[index].rendered,
	.swapchainCount     = 1,
	.pSwapchains        = &window->chain.handle,
	.pImageIndices      = &index};
	s->base.presentation_pending = true;
	VkResult result              = vkQueuePresentKHR(s->queue, &info);
	if (result == VK_SUCCESS)
		return true;
	window->recreate = true;
	return result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR || vkx_check(result, "present");
}
