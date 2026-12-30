#include "internal.h"
#include <SDL3/SDL_vulkan.h>
#include <SDL3/SDL_timer.h>

static bool select_device(vkx_t *s, VkPhysicalDevice physical)
{
	VkPhysicalDeviceProperties props;
	vkGetPhysicalDeviceProperties(physical, &props);
	if (props.apiVersion < VK_API_VERSION_1_3)
		return false;
	VkPhysicalDeviceDynamicRenderingFeatures rendering = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES};
	VkPhysicalDeviceFeatures2                features  = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rendering};
	vkGetPhysicalDeviceFeatures2(physical, &features);
	if (!rendering.dynamicRendering)
		return false;
	uint32_t count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, NULL);
	VkQueueFamilyProperties *families = calloc(count, sizeof(*families));
	if (!families)
		return false;
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families);
	vrx_vulkan_device_t *gpu = &s->context.gpu;
	for (uint32_t i = 0; i < count; i++) {
		if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
			continue;
		if (gpu->device && gpu->family != i)
			continue;
		VkBool32 supported;
		if (s->windows[0].surface && (vkGetPhysicalDeviceSurfaceSupportKHR(physical, i, s->windows[0].surface, &supported) != VK_SUCCESS || !supported))
			continue;
		gpu->physical            = physical;
		gpu->family              = i;
		s->limits                = props.limits;
		vrx_capabilities_t *caps = &s->base.caps;
		caps->max_indirect_draws = 1;
		if (!gpu->device && features.features.drawIndirectFirstInstance) {
			caps->indirect_first_instance = true;
			if (features.features.multiDrawIndirect) {
				caps->max_indirect_draws             = props.limits.maxDrawIndirectCount;
				VkPhysicalDeviceVulkan12Features v12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
				features.pNext                       = &v12;
				vkGetPhysicalDeviceFeatures2(physical, &features);
				caps->indirect_count = v12.drawIndirectCount;
			}
		}
		if (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) {
			vrx_compute_limits_t *c = &s->base.caps.compute;
			c->invocations          = s->limits.maxComputeWorkGroupInvocations;
			c->storage_bytes        = s->limits.maxStorageBufferRange;
			for (unsigned j = 0; j < 3; ++j) {
				c->groups[j] = s->limits.maxComputeWorkGroupCount[j];
				c->local[j]  = s->limits.maxComputeWorkGroupSize[j];
			}
		}
		free(families);
		return true;
	}
	free(families);
	return false;
}

static bool create_device(vkx_t *s, bool debug)
{
	uint32_t           extension_count = 0;
	const char *const *extensions      = NULL;
	if (s->windows[0].window) {
		extensions = SDL_Vulkan_GetInstanceExtensions(&extension_count);
		if (!extensions)
			return false;
	}
	const char          *layer = "VK_LAYER_KHRONOS_validation";
	VkApplicationInfo    app   = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "VRX", .apiVersion = VK_API_VERSION_1_3};
	VkInstanceCreateInfo info  = {
	 .sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
	 .pApplicationInfo        = &app,
	 .enabledExtensionCount   = extension_count,
	 .ppEnabledExtensionNames = extensions,
	 .enabledLayerCount       = debug,
	 .ppEnabledLayerNames     = &layer};
	if (!VKX(vkCreateInstance(&info, NULL, &s->instance)))
		return false;
	if (s->windows[0].window && !SDL_Vulkan_CreateSurface(s->windows[0].window, s->instance, NULL, &s->windows[0].surface))
		return false;
	uint32_t count = 0;
	if (!VKX(vkEnumeratePhysicalDevices(s->instance, &count, NULL)))
		return false;
	VkPhysicalDevice *devices = calloc(count, sizeof(*devices));
	if (!devices)
		return SDL_OutOfMemory();
	bool ok = VKX(vkEnumeratePhysicalDevices(s->instance, &count, devices));
	if (ok)
		for (uint32_t i = 0; i < count; i++)
			if (select_device(s, devices[i]))
				break;
	free(devices);
	vrx_vulkan_device_t *gpu = &s->context.gpu;
	if (!ok)
		return false;
	if (!gpu->physical)
		return SDL_SetError("VRX requires Vulkan 1.3, dynamic rendering and a compatible graphics queue");
	float                   priority = 1;
	VkDeviceQueueCreateInfo queue    = {
	   .sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
	   .queueFamilyIndex = gpu->family,
	   .queueCount       = 1,
	   .pQueuePriorities = &priority};
	VkPhysicalDeviceDynamicRenderingFeatures rendering = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, .dynamicRendering = VK_TRUE};
	const vrx_capabilities_t                *caps      = &s->base.caps;
	VkPhysicalDeviceFeatures                 enabled   = {.multiDrawIndirect = caps->max_indirect_draws > 1, .drawIndirectFirstInstance = caps->indirect_first_instance};
	VkPhysicalDeviceVulkan12Features         v12       = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .drawIndirectCount = caps->indirect_count};
	rendering.pNext                                    = &v12;
	const char        *swapchain                       = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
	VkDeviceCreateInfo device                          = {
	                         .sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
	                         .pNext                   = &rendering,
	                         .pEnabledFeatures        = &enabled,
	                         .queueCreateInfoCount    = 1,
	                         .pQueueCreateInfos       = &queue,
	                         .enabledExtensionCount   = s->windows[0].window != NULL,
	                         .ppEnabledExtensionNames = &swapchain};
	return VKX(vkCreateDevice(gpu->physical, &device, NULL, &gpu->device));
}

static bool pipeline(const void *context, uint32_t id, vrx_pipeline_inputs_t *inputs)
{
	const vrx_vulkan_views_t *v = context;
	if (!v->pipelines || id >= v->pipeline_count)
		return false;
	const vrx_vulkan_pipeline_t *p = &v->pipelines[id];
	*inputs                        = (vrx_pipeline_inputs_t){p->stride, p->samplers, p->instances};
	return p->pipeline && vrx_pipeline_layout(p->instances) && p->stride && p->samplers <= VKX_SAMPLERS;
}

static bool material(const void *context, uint32_t id, vrx_material_views_t *views)
{
	const vrx_vulkan_views_t *v = context;
	if (!v->materials || id >= v->material_count)
		return false;
	const vrx_vulkan_material_t *m = &v->materials[id];
	*views                         = (vrx_material_views_t){m->views, m->count};
	return views->count <= VKX_SAMPLERS && (!views->count || m->pairs);
}

static vrx_sampler_pair_t pair(const void *context, uint32_t id, uint32_t index)
{
	const vrx_vulkan_views_t *v = context;
	vrx_vulkan_pair_t         p = v->materials[id].pairs[index];
	return (vrx_sampler_pair_t){(uint64_t)p.view, (uint64_t)p.sampler};
}

vkx_t *vkx_open(const vrx_vulkan_desc_t *d, bool managed)
{
	if (!d) {
		SDL_SetError("Missing VRX Vulkan settings");
		return NULL;
	}
	vrx_vulkan_device_t gpu = d->context.gpu;
	vrx_vulkan_target_t t   = d->context.target;
	if (!!gpu.device != !!gpu.physical || !!t.image != !!t.view || (t.image && !gpu.device) ||
	    (d->window ? (gpu.device || t.image || t.extent.width || t.extent.height || !(SDL_GetWindowFlags(d->window) & SDL_WINDOW_VULKAN)) :
	                 (!t.extent.width || !t.extent.height))) {
		SDL_SetError("VRX requires a Vulkan window or a valid offscreen target and device");
		return NULL;
	}
	vkx_t *s = calloc(1, sizeof(*s) + (managed ? sizeof(*s->tables) : 0));
	if (!s) {
		SDL_OutOfMemory();
		return NULL;
	}
	s->base.ops          = &vkx_ops;
	s->context           = d->context;
	s->windows[0].window = d->window;
	if (gpu.device) {
		if (!select_device(s, gpu.physical)) {
			SDL_SetError("Incompatible borrowed VRX Vulkan device or queue family");
			goto fail;
		}
	} else if (!create_device(s, d->debug))
		goto fail;
	gpu       = s->context.gpu;
	s->device = gpu.device;
	vkGetDeviceQueue(s->device, gpu.family, 0, &s->queue);
	vkGetPhysicalDeviceMemoryProperties(gpu.physical, &s->memory);
	s->alignment = s->limits.minUniformBufferOffsetAlignment;
	if (s->alignment < 64)
		s->alignment = 64;
	if (!vkx_target(s) || !vkx_layouts(s))
		goto fail;
	if (managed)
		s->views = (vrx_vulkan_views_t){s->tables->pipelines, VRX_BINDING_SLOTS, s->tables->materials, VRX_BINDING_SLOTS};
	s->base.caps.presentation           = s->windows[0].window != NULL;
	s->base.caps.offscreen              = true;
	s->base.caps.max_instances_per_draw = UINT32_MAX;

	s->base.device  = (vrx_device_t){.clock_ns = SDL_GetTicksNS, .context = &s->views, .pipeline = pipeline, .material = material, .pair = pair};
	s->base.buffers = (vrx_buffer_ops_t){s, vkx_create_buffer, vkx_destroy_buffer, vkx_create_color, vkx_alias_color, vkx_destroy_color};
	return s;
fail:
	vkx_close(&s->base);
	return NULL;
}

bool vkx_idle(vrx_backend_state_t *base)
{
	vkx_t *s = (vkx_t *)base;
	/* An acquired image can be abandoned before the queue has waited on
	 * its semaphore. Enqueue that wait exactly once, even across idle retries. */
	if (s->unconsumed_count) {
		VkPipelineStageFlags stages[VRX_MAX_WINDOW_TARGETS];
		for (unsigned i = 0; i < s->unconsumed_count; ++i)
			stages[i] = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		VkSubmitInfo wait = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = s->unconsumed_count, .pWaitSemaphores = s->unconsumed, .pWaitDstStageMask = stages};
		if (!VKX(vkQueueSubmit(s->queue, 1, &wait, VK_NULL_HANDLE)))
			return false;
		s->unconsumed_count = 0;
	}
	if (!VKX(vkQueueWaitIdle(s->queue)))
		return false;
	base->presentation_pending = false;
	return true;
}

static void release_slot(vkx_t *s, vkx_slot_t *slot)
{
	vkDestroyCommandPool(s->device, slot->pool, NULL);
	vkDestroyDescriptorPool(s->device, slot->descriptors, NULL);
	vkDestroyFence(s->device, slot->fence, NULL);
	vkx_free(s, &slot->staging);
	vkx_free(s, &slot->local);
	vkx_free(s, &slot->uniforms);
	free(slot->materials);
}

void vkx_close(vrx_backend_state_t *base)
{
	vkx_t *s = (vkx_t *)base;
	if (s->device) {
		release_slot(s, &s->setup);
		for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
			release_slot(s, &s->slots[i]);
		for (unsigned i = 0; i <= VKX_SAMPLERS; i++) {
			vkDestroyPipelineLayout(s->device, s->layouts[i], NULL);
			vkDestroyDescriptorSetLayout(s->device, s->materials[i], NULL);
		}
		vkDestroyDescriptorSetLayout(s->device, s->storage, NULL);
		vkDestroyDescriptorSetLayout(s->device, s->uniform, NULL);
		vkx_release_target(s);
	}
	for (unsigned i = 0; i < VRX_MAX_WINDOW_TARGETS; ++i)
		if (s->windows[i].surface)
			vkx_release_window(base, i);
	if (s->instance && s->device)
		vkDestroyDevice(s->device, NULL);
	if (s->instance)
		vkDestroyInstance(s->instance, NULL);
	free(s);
}

bool vkx_memory(vkx_t *s, VkMemoryRequirements req, VkMemoryPropertyFlags flags, VkMemoryPropertyFlags preferred, VkDeviceMemory *memory)
{
	uint32_t choice = UINT32_MAX;
	for (uint32_t i = 0; i < s->memory.memoryTypeCount; i++) {
		if (!(req.memoryTypeBits & (1u << i)) || (s->memory.memoryTypes[i].propertyFlags & flags) != flags)
			continue;
		if (choice == UINT32_MAX)
			choice = i;
		if ((s->memory.memoryTypes[i].propertyFlags & preferred) == preferred) {
			choice = i;
			break;
		}
	}
	if (choice == UINT32_MAX)
		return SDL_SetError("No compatible Vulkan memory type for flags %u", flags);
	VkMemoryAllocateInfo info = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size, .memoryTypeIndex = choice};
	return VKX(vkAllocateMemory(s->device, &info, NULL, memory));
}

void vkx_free(vkx_t *s, vkx_buffer_t *b)
{
	if (b->mapped)
		vkUnmapMemory(s->device, b->memory);
	vkDestroyBuffer(s->device, b->handle, NULL);
	vkFreeMemory(s->device, b->memory, NULL);
	*b = (vkx_buffer_t){0};
}

bool vkx_buffer(vkx_t *s, vkx_buffer_t *b, VkDeviceSize bytes, VkBufferUsageFlags usage, VkMemoryPropertyFlags flags)
{
	VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = bytes, .usage = usage};
	if (!VKX(vkCreateBuffer(s->device, &info, NULL, &b->handle)))
		return false;
	VkMemoryRequirements req;
	vkGetBufferMemoryRequirements(s->device, b->handle, &req);
	bool                  host      = flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
	VkMemoryPropertyFlags preferred = flags == VKX_HOST && (usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0;
	if (!vkx_memory(s, req, flags, preferred, &b->memory) || !VKX(vkBindBufferMemory(s->device, b->handle, b->memory, 0)) ||
	    (host && !VKX(vkMapMemory(s->device, b->memory, 0, VK_WHOLE_SIZE, 0, &b->mapped)))) {
		vkx_free(s, b);
		return false;
	}
	return true;
}

void *vkx_create_buffer(void *context, const vrx_buffer_desc_t *d, vrx_resource_lifetime_t lifetime)
{
	vkx_t             *s     = context;
	VkBufferUsageFlags flags = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if (d->memory == VRX_MEMORY_GPU)
		flags |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	if (d->usage & VRX_BUFFER_VERTEX)
		flags |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	if (d->usage & VRX_BUFFER_INDEX)
		flags |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	if (d->usage & VRX_BUFFER_INDIRECT)
		flags |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
	if (d->usage & (VRX_BUFFER_STORAGE | VRX_BUFFER_COMPUTE)) {
		if ((((uint64_t)d->byte_size + 3u) & ~UINT64_C(3)) > s->limits.maxStorageBufferRange) {
			SDL_SetError("VRX storage exceeds maxStorageBufferRange");
			return NULL;
		}
		flags |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	}
	if (d->usage == VRX_BUFFER_COPY_SRC)
		flags = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	vkx_buffer_t *b = calloc(1, sizeof(*b));
	if (!b) {
		SDL_OutOfMemory();
		return NULL;
	}
	VkMemoryPropertyFlags memory = d->memory == VRX_MEMORY_GPU ? VKX_DEVICE : VKX_HOST;
	if (lifetime == VRX_LIFETIME_FRAME && (d->usage & VRX_BUFFER_STORAGE) &&
	    (vkx_direct(s->placement.producers) || vkx_direct(s->placement.records)))
		memory = VKX_MAPPED_LOCAL;
	if (!vkx_buffer(s, b, ((VkDeviceSize)d->byte_size + 3) & ~(VkDeviceSize)3, flags, memory)) {
		free(b);
		return NULL;
	}
	return b;
}

void vkx_destroy_buffer(void *context, vrx_memory_class_t memory, void *native)
{
	(void)memory;
	vkx_free(context, native);
	free(native);
}
