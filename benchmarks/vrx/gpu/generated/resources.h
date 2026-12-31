/* Dedicated allocations for one serial, headless submission at a time. */
static VkCommandPool    pool;
static VkCommandBuffer  cmd;
static VkQueue          queue;
static VkDescriptorPool descriptors;

static void require(bool condition, const char *why)
{
	if (!condition) {
		fprintf(stderr, "%s\n", why);
		exit(1);
	}
}

static VkDeviceMemory allocate(VkMemoryRequirements req, VkMemoryPropertyFlags properties, bool address)
{
	uint32_t type = 0;
	while (type < memory_types.memoryTypeCount &&
	       (!(req.memoryTypeBits & (1u << type)) || (memory_types.memoryTypes[type].propertyFlags & properties) != properties))
		++type;
	require(type < memory_types.memoryTypeCount, "No compatible memory type");
	VkMemoryAllocateFlagsInfo flags = {TYPE(MEMORY_ALLOCATE_FLAGS_INFO), .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
	VkMemoryAllocateInfo      info  = {TYPE(MEMORY_ALLOCATE_INFO), .pNext = address ? &flags : NULL, .allocationSize = req.size, .memoryTypeIndex = type};
	VkDeviceMemory            memory;
	VK(vkAllocateMemory(device, &info, NULL, &memory));
	return memory;
}

static Buffer buffer(VkDeviceSize size, VkBufferUsageFlags2KHR usage, uint32_t types)
{
	bool                             scratch = (usage & VK_BUFFER_USAGE_2_PREPROCESS_BUFFER_BIT_EXT) != 0;
	Buffer                           b       = {.size = size};
	VkBufferUsageFlags2CreateInfoKHR flags   = {TYPE(BUFFER_USAGE_FLAGS_2_CREATE_INFO_KHR), .usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
	VkBufferCreateInfo               info    = {TYPE(BUFFER_CREATE_INFO), .pNext = &flags, .size = size};
	VK(vkCreateBuffer(device, &info, NULL, &b.handle));
	VkMemoryRequirements req;
	vkGetBufferMemoryRequirements(device, b.handle, &req);
	req.memoryTypeBits &= types;
	b.memory = allocate(req, scratch ? 0 : VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
	VK(vkBindBufferMemory(device, b.handle, b.memory, 0));
	b.address = vkGetBufferDeviceAddress(device, &(VkBufferDeviceAddressInfo){TYPE(BUFFER_DEVICE_ADDRESS_INFO), .buffer = b.handle});
	require(b.address != 0, "Missing buffer address");
	if (!scratch)
		VK(vkMapMemory(device, b.memory, 0, size, 0, &b.mapped));
	return b;
}

static Buffer host(VkDeviceSize size, VkBufferUsageFlags usage)
{
	return buffer(size, usage, UINT32_MAX);
}

static void release(Buffer b)
{
	if (b.mapped)
		vkUnmapMemory(device, b.memory);
	vkDestroyBuffer(device, b.handle, NULL);
	vkFreeMemory(device, b.memory, NULL);
}

static const VkImageSubresourceRange color = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
static Image                         image(uint32_t side, VkImageUsageFlags usage)
{
	Image             result;
	VkImageCreateInfo info = {
	TYPE(IMAGE_CREATE_INFO), .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
	.extent = {side, side, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = usage};
	VK(vkCreateImage(device, &info, NULL, &result.image));
	VkMemoryRequirements req;
	vkGetImageMemoryRequirements(device, result.image, &req);
	result.memory = allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
	VK(vkBindImageMemory(device, result.image, result.memory, 0));
	VkImageViewCreateInfo view = {TYPE(IMAGE_VIEW_CREATE_INFO), .image = result.image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = info.format, .subresourceRange = color};
	VK(vkCreateImageView(device, &view, NULL, &result.view));
	return result;
}

static void release_image(Image i)
{
	vkDestroyImageView(device, i.view, NULL);
	vkDestroyImage(device, i.image, NULL);
	vkFreeMemory(device, i.memory, NULL);
}

static void transition(Image i, VkImageLayout before, VkImageLayout after, VkPipelineStageFlags src, VkAccessFlags writes, VkPipelineStageFlags dst, VkAccessFlags reads)
{
	VkImageMemoryBarrier barrier = {
	TYPE(IMAGE_MEMORY_BARRIER), .srcAccessMask = writes, .dstAccessMask = reads, .oldLayout = before, .newLayout = after,
	.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = i.image, .subresourceRange = color};
	vkCmdPipelineBarrier(cmd, src, dst, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void begin(void)
{
	VK(vkResetCommandPool(device, pool, 0));
	VK(vkBeginCommandBuffer(cmd, &(VkCommandBufferBeginInfo){TYPE(COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
}

static void finish(void)
{
	VK(vkEndCommandBuffer(cmd));
	VK(vkQueueSubmit(queue, 1, &(VkSubmitInfo){TYPE(SUBMIT_INFO), .commandBufferCount = 1, .pCommandBuffers = &cmd}, VK_NULL_HANDLE));
	VK(vkQueueWaitIdle(queue));
	require(!errors, "Validation failed during submission");
}

static void bind_buffer(VkDescriptorSet set, uint32_t slot, Buffer b, VkDescriptorType type)
{
	VkDescriptorBufferInfo range = {b.handle, 0, b.size};
	VkWriteDescriptorSet   write = {TYPE(WRITE_DESCRIPTOR_SET), .dstSet = set, .dstBinding = slot, .descriptorCount = 1, .descriptorType = type, .pBufferInfo = &range};
	vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

static void sets(VkDescriptorSetLayout layouts[3], VkDescriptorSet result[3])
{
	VkDescriptorSetAllocateInfo alloc = {TYPE(DESCRIPTOR_SET_ALLOCATE_INFO), .descriptorPool = descriptors, .descriptorSetCount = 3, .pSetLayouts = layouts};
	VK(vkAllocateDescriptorSets(device, &alloc, result));
}
