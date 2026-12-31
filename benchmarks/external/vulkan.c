/* Offscreen Vulkan device and assets for the direct and VRX paths. */
#include "scene.h"
#include <vrx/vrx_vulkan.h>
#include "native_vert.h"
#include "push_vert.h"
#include "affine_vert.h"

static const uint32_t fragment[] =
#include "../flecs/src/scaling_spv.h"
;

#define VK(call)                                                \
	do {                                                        \
		VkResult result = (call);                               \
		if (result != VK_SUCCESS) {                             \
			fprintf(stderr, "%s failed (%d)\n", #call, result); \
			exit(1);                                            \
		}                                                       \
	} while (0)
#define INFO(type) .sType = VK_STRUCTURE_TYPE_##type
enum { SLOTS = VRX_FRAMES_IN_FLIGHT,
	PAGE     = 32768,
	SECTION  = 4096 };
typedef struct {
	VkBuffer       handle;
	VkDeviceMemory memory;
	void          *mapped;
} Buffer;
typedef struct {
	VkImage        handle;
	VkImageView    view;
	VkDeviceMemory memory;
} Image;
typedef struct {
	VkFence         fence;
	VkCommandBuffer cmd;
	Buffer          upload, *uniforms;
	VkDescriptorSet storage_set, *uniform_sets, *materials;
} Slot;

static VkInstance                       instance;
static VkPhysicalDeviceMemoryProperties memory;
static VkDevice                         device;
static VkQueue                          queue;
static VkCommandPool                    commands;
static VkRenderPass                     pass;
static VkFramebuffer                    framebuffer;
static VkDescriptorPool                 descriptors;
static VkDescriptorSetLayout            layouts[4];
static VkDescriptorSet                  empty, cached[MATERIALS];
static VkPipelineLayout                 layout;
static VkPipeline                       pipeline;
static VkSampler                        sampler;
static Image                            target, textures[MATERIALS];
static Buffer                           vertices, indices, storage[SLOTS], download;
static Slot                             slots[SLOTS];
static unsigned                         slot_index, stride, per_page, pages, destinations;
static Draw                            *draws;
static Matrix                          *scratch;
static const VkImageSubresourceRange    color = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
static const VkImageSubresourceLayers   layer = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};

static void create_commands(unsigned family)
{
	VK(vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){INFO(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = family, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &commands));
	for (unsigned i = 0; i < SLOTS; i++) {
		VK(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){INFO(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = commands, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1}, &slots[i].cmd));
		VK(vkCreateFence(device, &(VkFenceCreateInfo){INFO(FENCE_CREATE_INFO), .flags = VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &slots[i].fence));
	}
}

static void open_device(void)
{
	VkApplicationInfo app = {INFO(APPLICATION_INFO), .apiVersion = VK_API_VERSION_1_1};
	VK(vkCreateInstance(&(VkInstanceCreateInfo){INFO(INSTANCE_CREATE_INFO), .pApplicationInfo = &app}, NULL, &instance));
	VkPhysicalDevice physical;
	uint32_t         n = 1;
	VK(vkEnumeratePhysicalDevices(instance, &n, &physical));
	REQUIRE(n == 1);
	VkPhysicalDeviceProperties props;
	vkGetPhysicalDeviceProperties(physical, &props);
	REQUIRE(props.apiVersion >= VK_API_VERSION_1_1);
	vkGetPhysicalDeviceMemoryProperties(physical, &memory);
	stride = props.limits.minUniformBufferOffsetAlignment;
	if (stride < sizeof(uint32_t))
		stride = sizeof(uint32_t);
	/* Match SDL's rollover before a full uniform section could hit the end. */
	per_page = (PAGE - SECTION - 1) / stride;
	REQUIRE(per_page > 0);
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, NULL);
	VkQueueFamilyProperties families[n];
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, families);
	unsigned family = 0;
	while (family < n && (!(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !families[family].timestampValidBits))
		family++;
	REQUIRE(family < n);
	float                   priority = 1;
	VkDeviceQueueCreateInfo q        = {INFO(DEVICE_QUEUE_CREATE_INFO), .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &priority};
	VK(vkCreateDevice(physical, &(VkDeviceCreateInfo){INFO(DEVICE_CREATE_INFO), .queueCreateInfoCount = 1, .pQueueCreateInfos = &q}, NULL, &device));
	vkGetDeviceQueue(device, family, 0, &queue);
	create_commands(family);
}

typedef enum { LOCAL,
	MAPPED_LOCAL,
	CACHED_HOST,
	UNCACHED_HOST } Placement;

static VkDeviceMemory allocate(VkMemoryRequirements req, Placement placement)
{
	const VkMemoryPropertyFlags host       = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	const VkMemoryPropertyFlags local      = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
	const VkMemoryPropertyFlags cached     = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
	VkMemoryPropertyFlags       required[] = {local, host | local, host | cached, host};
	VkMemoryPropertyFlags       excluded[] = {0, 0, local, local | cached};
	unsigned                    i;
	for (i = 0; i < memory.memoryTypeCount; i++) {
		VkMemoryPropertyFlags flags = memory.memoryTypes[i].propertyFlags;
		if ((req.memoryTypeBits & (1u << i)) && (flags & required[placement]) == required[placement] && !(flags & excluded[placement]))
			break;
	}
	REQUIRE(i < memory.memoryTypeCount);
	VkDeviceMemory allocation;
	VK(vkAllocateMemory(device, &(VkMemoryAllocateInfo){INFO(MEMORY_ALLOCATE_INFO), .allocationSize = req.size, .memoryTypeIndex = i}, NULL, &allocation));
	return allocation;
}

static Buffer buffer(unsigned size, VkBufferUsageFlags usage, Placement placement)
{
	Buffer b = {0};
	VK(vkCreateBuffer(device, &(VkBufferCreateInfo){INFO(BUFFER_CREATE_INFO), .size = size, .usage = usage}, NULL, &b.handle));
	VkMemoryRequirements req;
	vkGetBufferMemoryRequirements(device, b.handle, &req);
	b.memory = allocate(req, placement);
	VK(vkBindBufferMemory(device, b.handle, b.memory, 0));
	if (placement != LOCAL)
		VK(vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped));
	return b;
}

static void free_buffer(Buffer b)
{
	if (b.mapped)
		vkUnmapMemory(device, b.memory);
	vkDestroyBuffer(device, b.handle, NULL);
	vkFreeMemory(device, b.memory, NULL);
}

static Image image(VkFormat format, VkExtent3D extent, VkImageUsageFlags usage)
{
	Image img;
	VK(vkCreateImage(device, &(VkImageCreateInfo){INFO(IMAGE_CREATE_INFO), .format = format, .imageType = VK_IMAGE_TYPE_2D, .extent = extent, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = usage}, NULL, &img.handle));
	VkMemoryRequirements req;
	vkGetImageMemoryRequirements(device, img.handle, &req);
	img.memory = allocate(req, LOCAL);
	VK(vkBindImageMemory(device, img.handle, img.memory, 0));
	VK(vkCreateImageView(device, &(VkImageViewCreateInfo){INFO(IMAGE_VIEW_CREATE_INFO), .image = img.handle, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format, .subresourceRange = color}, NULL, &img.view));
	return img;
}

static void free_image(Image img)
{
	vkDestroyImageView(device, img.view, NULL);
	vkDestroyImage(device, img.handle, NULL);
	vkFreeMemory(device, img.memory, NULL);
}

static void transition(VkCommandBuffer cmd, Image img, VkImageLayout old, VkImageLayout next,
VkPipelineStageFlags src, VkAccessFlags before, VkPipelineStageFlags dst, VkAccessFlags after)
{
	VkImageMemoryBarrier barrier = {INFO(IMAGE_MEMORY_BARRIER), .image = img.handle, .subresourceRange = color,
	.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
	.srcAccessMask = before, .dstAccessMask = after, .oldLayout = old, .newLayout = next};
	vkCmdPipelineBarrier(cmd, src, dst, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static VkCommandBuffer begin(Slot *slot)
{
	VK(vkWaitForFences(device, 1, &slot->fence, VK_TRUE, UINT64_MAX));
	VK(vkResetFences(device, 1, &slot->fence));
	VK(vkBeginCommandBuffer(slot->cmd, &(VkCommandBufferBeginInfo){INFO(COMMAND_BUFFER_BEGIN_INFO),
	                                   .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
	return slot->cmd;
}

static void submit(Slot *slot, bool drain)
{
	VK(vkEndCommandBuffer(slot->cmd));
	VK(vkQueueSubmit(queue, 1, &(VkSubmitInfo){INFO(SUBMIT_INFO), .commandBufferCount = 1, .pCommandBuffers = &slot->cmd}, slot->fence));
	if (drain)
		VK(vkWaitForFences(device, 1, &slot->fence, VK_TRUE, UINT64_MAX));
}

static void material_images(void)
{
	VK(vkCreateSampler(device, &(VkSamplerCreateInfo){INFO(SAMPLER_CREATE_INFO)}, NULL, &sampler));
	Buffer          src = buffer(4 * MATERIALS, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, CACHED_HOST);
	VkCommandBuffer cmd = begin(slots);
	for (unsigned i = 0; i < MATERIALS; i++) {
		((uint32_t *)src.mapped)[i] = 0xff000000u | (i << 8);
		Image img = textures[i] = image(VK_FORMAT_R8G8B8A8_UNORM, (VkExtent3D){1, 1, 1}, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
		transition(cmd, img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
		vkCmdCopyBufferToImage(cmd, src.handle, img.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
		&(VkBufferImageCopy){.bufferOffset = 4 * i, .imageSubresource = layer, .imageExtent = {1, 1, 1}});
		transition(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
	}
	submit(slots, true);
	free_buffer(src);
}

static void upload_geometry(const SceneInput *s);

static void assets(const SceneInput *s)
{
	vertices       = buffer(s->vertices_B, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, LOCAL);
	indices        = buffer(s->indices_B, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, LOCAL);
	unsigned bytes = (s->controls.indirect ? 100 : 80) * s->count;
	destinations   = s->controls.slots ? SLOTS : 1;
	for (unsigned i = 0; i < destinations; i++)
		storage[i] = buffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | (s->controls.indirect ? VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT : 0), LOCAL);
	const Placement staging[] = {[HOST_CACHED] = CACHED_HOST, [HOST_UNCACHED] = UNCACHED_HOST, [DEVICE_MAPPED] = MAPPED_LOCAL, [DEVICE_COPY] = MAPPED_LOCAL};
	if (s->controls.staging == DEVICE_COPY) {
		scratch = malloc(bytes);
		REQUIRE(scratch);
	}
	for (unsigned i = 0; i < SLOTS; i++)
		slots[i].upload = buffer(bytes + (s->resident ? 0 : s->vertices_B + s->indices_B), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging[s->controls.staging]);
	download = buffer(PIXELS * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, CACHED_HOST);
	material_images();
	if (!s->resident)
		return;
	upload_geometry(s);
}

static void upload_geometry(const SceneInput *s)
{
	VkCommandBuffer cmd;
	Buffer          src;
	src = buffer(s->vertices_B + s->indices_B, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, CACHED_HOST);
	memcpy(src.mapped, s->vertices, s->vertices_B);
	memcpy((char *)src.mapped + s->vertices_B, s->indices, s->indices_B);
	cmd = begin(slots);
	vkCmdCopyBuffer(cmd, src.handle, vertices.handle, 1, &(VkBufferCopy){0, 0, s->vertices_B});
	vkCmdCopyBuffer(cmd, src.handle, indices.handle, 1, &(VkBufferCopy){s->vertices_B, 0, s->indices_B});
	VkMemoryBarrier ready = {INFO(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
	.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &ready, 0, NULL, 0, NULL);
	submit(slots, true);
	free_buffer(src);
}

static void render_target(void)
{
	VkFormat format                    = VK_FORMAT_B8G8R8A8_UNORM;
	target                             = image(format, (VkExtent3D){WIDTH, HEIGHT, 1}, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
	VkAttachmentDescription attachment = {.format = format, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkAttachmentReference   ref        = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkSubpassDescription    sub        = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref};
	/* Discard the old contents only after the previous writer or readback. */
	VkSubpassDependency dep = {.srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0, .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT, .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
	VK(vkCreateRenderPass(device, &(VkRenderPassCreateInfo){INFO(RENDER_PASS_CREATE_INFO), .attachmentCount = 1, .pAttachments = &attachment, .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 1, .pDependencies = &dep}, NULL, &pass));
	VK(vkCreateFramebuffer(device, &(VkFramebufferCreateInfo){INFO(FRAMEBUFFER_CREATE_INFO), .renderPass = pass, .attachmentCount = 1, .pAttachments = &target.view, .width = WIDTH, .height = HEIGHT, .layers = 1}, NULL, &framebuffer));
}

static VkDescriptorSet set(unsigned index)
{
	VkDescriptorSet result_set;
	VK(vkAllocateDescriptorSets(device, &(VkDescriptorSetAllocateInfo){INFO(DESCRIPTOR_SET_ALLOCATE_INFO), .descriptorPool = descriptors, .descriptorSetCount = 1, .pSetLayouts = layouts + index}, &result_set));
	return result_set;
}

static void write_material(VkDescriptorSet dest, unsigned material)
{
	VkDescriptorImageInfo image_info = {sampler, textures[material].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	VkWriteDescriptorSet  write      = {INFO(WRITE_DESCRIPTOR_SET), .dstSet = dest, .descriptorCount = 1,
	      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &image_info};
	vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

static void write_storage(VkDescriptorSet dest, Buffer data)
{
	VkDescriptorBufferInfo info = {data.handle, 0, VK_WHOLE_SIZE};
	VkWriteDescriptorSet   writes[2];
	for (unsigned i = 0; i < 2; i++)
		writes[i] = (VkWriteDescriptorSet){INFO(WRITE_DESCRIPTOR_SET), .dstSet = dest, .dstBinding = i,
		.descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &info};
	vkUpdateDescriptorSets(device, 2, writes, 0, NULL);
}

static void write_uniform(Slot *slot, unsigned page)
{
	VkDescriptorBufferInfo info  = {slot->uniforms[page].handle, 0, SECTION};
	VkWriteDescriptorSet   write = {INFO(WRITE_DESCRIPTOR_SET), .dstSet = slot->uniform_sets[page],
	  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .pBufferInfo = &info};
	vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

static void bindings(const SceneInput *s)
{
	Controls c                     = s->controls;
	unsigned n                     = draw_capacity(s);
	pages                          = c.push ? 0 : (n + per_page - 1) / per_page;
	unsigned             materials = c.cache_material ? MATERIALS : SLOTS * (s->kind == ROCKS || s->kind == VARIED || s->kind == PAINTER ? n : 1);
	VkDescriptorPoolSize sizes[]   = {
    {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, SLOTS * 2},
    {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, materials},
    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, SLOTS * pages}};
	VK(vkCreateDescriptorPool(device, &(VkDescriptorPoolCreateInfo){INFO(DESCRIPTOR_POOL_CREATE_INFO), .poolSizeCount = c.push ? 2 : 3, .pPoolSizes = sizes, .maxSets = SLOTS * (1 + pages) + materials + 2}, NULL, &descriptors));
	VkDescriptorSetLayoutBinding bindings[] = {
	{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL},
	{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL},
	{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL},
	{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
	unsigned counts[] = {2, !c.push, 1, 0};
	for (unsigned i = 0; i < 4; i++)
		VK(vkCreateDescriptorSetLayout(device, &(VkDescriptorSetLayoutCreateInfo){INFO(DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .bindingCount = counts[i], .pBindings = bindings + (i ? i + 1 : 0)}, NULL, layouts + i));
	VkPushConstantRange range = {VK_SHADER_STAGE_VERTEX_BIT, 0, 4};
	VK(vkCreatePipelineLayout(device, &(VkPipelineLayoutCreateInfo){INFO(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = 4, .pSetLayouts = layouts, .pushConstantRangeCount = c.push, .pPushConstantRanges = &range}, NULL, &layout));
	empty = set(3);
	if (c.cache_material)
		for (unsigned i = 0; i < MATERIALS; i++) {
			cached[i] = set(2);
			write_material(cached[i], i);
		}
	for (unsigned i = 0; i < SLOTS; i++) {
		Slot *slot        = slots + i;
		slot->storage_set = set(0);
		if (c.cache_frame)
			write_storage(slot->storage_set, storage[i % destinations]);
		if (pages) {
			slot->uniforms     = calloc(pages, sizeof(Buffer));
			slot->uniform_sets = calloc(pages, sizeof(VkDescriptorSet));
			REQUIRE(slot->uniforms && slot->uniform_sets);
			for (unsigned j = 0; j < pages; j++) {
				slot->uniforms[j]     = buffer(PAGE, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, c.host_uniform ? UNCACHED_HOST : MAPPED_LOCAL);
				slot->uniform_sets[j] = set(1);
				if (c.cache_frame)
					write_uniform(slot, j);
			}
		}
		/* Each update targets an unreferenced set. Never rewrite a set
		 * already bound by this recording or by an outstanding slot. */
		if (!c.cache_material) {
			slot->materials = calloc(materials / SLOTS, sizeof(VkDescriptorSet));
			REQUIRE(slot->materials);
			for (unsigned j = 0; j < materials / SLOTS; j++)
				slot->materials[j] = set(2);
		}
	}
}

static VkShaderModule module(const uint32_t *code, size_t size)
{
	VkShaderModule shader;
	VK(vkCreateShaderModule(device, &(VkShaderModuleCreateInfo){INFO(SHADER_MODULE_CREATE_INFO), .pCode = code, .codeSize = size}, NULL, &shader));
	return shader;
}

static void create_pipeline(Controls c)
{
	VkShaderModule                  vs       = c.push ? module(push_vert, sizeof push_vert) : c.shader ? module(affine_vert, sizeof affine_vert) :
	                                                                                                     module(native_vert, sizeof native_vert);
	VkShaderModule                  fs       = module(fragment, sizeof fragment);
	VkPipelineShaderStageCreateInfo stages[] = {
	{INFO(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
	{INFO(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"}};
	VkVertexInputBindingDescription   binding      = {0, sizeof(vertex_t), VK_VERTEX_INPUT_RATE_VERTEX};
	VkVertexInputAttributeDescription attributes[] = {
	{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vertex_t, position)},
	{1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vertex_t, color)}};
	VkPipelineVertexInputStateCreateInfo   input    = {INFO(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO), .vertexBindingDescriptionCount = 1,
	     .pVertexBindingDescriptions = &binding, .vertexAttributeDescriptionCount = 2, .pVertexAttributeDescriptions = attributes};
	VkPipelineInputAssemblyStateCreateInfo assembly = {INFO(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO), .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
	VkViewport                             viewport = {0, HEIGHT, WIDTH, -HEIGHT, 0, 1};
	VkRect2D                               rect     = {{0, 0}, {WIDTH, HEIGHT}};
	VkPipelineViewportStateCreateInfo      view     = {INFO(PIPELINE_VIEWPORT_STATE_CREATE_INFO), .viewportCount = 1, .pViewports = &viewport, .scissorCount = 1, .pScissors = &rect};
	VkPipelineRasterizationStateCreateInfo raster   = {INFO(PIPELINE_RASTERIZATION_STATE_CREATE_INFO), .lineWidth = 1};
	VkPipelineMultisampleStateCreateInfo   samples  = {INFO(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO), .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
	VkPipelineColorBlendAttachmentState    output   = {.colorWriteMask = 15};
	VkPipelineColorBlendStateCreateInfo    blend    = {INFO(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO), .attachmentCount = 1, .pAttachments = &output};
	VkGraphicsPipelineCreateInfo           info     = {INFO(GRAPHICS_PIPELINE_CREATE_INFO), .stageCount = 2, .pStages = stages,
	              .pVertexInputState = &input, .pInputAssemblyState = &assembly, .pViewportState = &view, .pRasterizationState = &raster,
	              .pMultisampleState = &samples, .pColorBlendState = &blend, .layout = layout, .renderPass = pass};
	VK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));
	vkDestroyShaderModule(device, vs, NULL);
	vkDestroyShaderModule(device, fs, NULL);
}

static void init(const SceneInput *s)
{
	open_device();
	assets(s);
	render_target();
	bindings(s);
	create_pipeline(s->controls);
	draws = calloc(s->count, sizeof(Draw));
	REQUIRE(draws);
}

static void upload(VkCommandBuffer cmd, Buffer src, Buffer dst, unsigned offset, unsigned bytes, bool broad, VkAccessFlags access)
{
	VkPipelineStageFlags shader = broad ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : access == VK_ACCESS_SHADER_READ_BIT ? VK_PIPELINE_STAGE_VERTEX_SHADER_BIT :
	                                                                                                                 VK_PIPELINE_STAGE_VERTEX_INPUT_BIT;
	if (access & VK_ACCESS_INDIRECT_COMMAND_READ_BIT)
		shader = VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
	VkPipelineStageFlags  copy    = broad ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkBufferMemoryBarrier barrier = {INFO(BUFFER_MEMORY_BARRIER), .buffer = dst.handle, .size = bytes,
	.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
	.srcAccessMask = access, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT};
	vkCmdPipelineBarrier(cmd, shader, copy, 0, 0, NULL, 1, &barrier, 0, NULL);
	vkCmdCopyBuffer(cmd, src.handle, dst.handle, 1, &(VkBufferCopy){offset, 0, bytes});
	barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = access;
	vkCmdPipelineBarrier(cmd, copy, shader, 0, 0, NULL, 1, &barrier, 0, NULL);
}

static void render_scene(const SceneInput *s, Observation *o)
{
	uint64_t        start  = SDL_GetTicksNS();
	Slot           *slot   = slots + slot_index;
	VkCommandBuffer cmd    = begin(slot);
	uint64_t        begun  = SDL_GetTicksNS();
	char           *mapped = slot->upload.mapped;
	if (!s->resident) {
		memcpy(mapped, s->vertices, s->vertices_B);
		memcpy(mapped + s->vertices_B, s->indices, s->indices_B);
		mapped += s->vertices_B + s->indices_B;
	}
	Matrix *models = scratch ? scratch : (Matrix *)mapped;
	for (unsigned j = 0; j < s->count; j++)
		models[j] = s->items[j].model;
	o->draws = plan_draws(s, draws, models);
	REQUIRE(o->draws <= draw_capacity(s));
	if (scratch) {
		memcpy(mapped, scratch, 80 * s->count);
		o->uploads.host_regions = 1;
		o->uploads.host_bytes   = 80 * s->count;
	}
	unsigned      payload = 80 * s->count;
	VkAccessFlags access  = VK_ACCESS_SHADER_READ_BIT;
	if (s->controls.indirect) {
		uint64_t                      before = SDL_GetTicksNS();
		VkDrawIndexedIndirectCommand *a      = (void *)(mapped + payload);
		for (unsigned j = 0; j < o->draws; j++)
			a[j] = (VkDrawIndexedIndirectCommand){3, draws[j].count, 0, 0, 0};
		payload += o->draws * sizeof(*a);
		access |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
		o->argument_ns = SDL_GetTicksNS() - before;
	}
	uint64_t packed = SDL_GetTicksNS();

	Controls c    = s->controls;
	Buffer   data = storage[slot_index % destinations];
	if (!s->resident) {
		upload(cmd, slot->upload, vertices, 0, s->vertices_B, false, VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT);
		upload(cmd, slot->upload, indices, s->vertices_B, s->indices_B, false, VK_ACCESS_INDEX_READ_BIT);
	}
	upload(cmd, slot->upload, data, mapped - (char *)slot->upload.mapped, payload, c.broad, access);
	VkClearValue clear = {.color.float32 = {0, 0, 0, 1}};
	vkCmdBeginRenderPass(cmd, &(VkRenderPassBeginInfo){INFO(RENDER_PASS_BEGIN_INFO), .renderPass = pass, .framebuffer = framebuffer, .renderArea.extent = {WIDTH, HEIGHT}, .clearValueCount = 1, .pClearValues = &clear}, VK_SUBPASS_CONTENTS_INLINE);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
	if (!c.cache_frame)
		write_storage(slot->storage_set, data);
	VkDescriptorSet sets[] = {slot->storage_set, empty, VK_NULL_HANDLE, empty};
	bool            first = c.addressing & FIRST_INDEX, base = c.addressing & BASE_VERTEX;
	unsigned        changes = 0;
	for (unsigned j = 0; j < o->draws; j++) {
		Draw d = draws[j];
		if (!j || draws[j - 1].material != d.material) {
			if (c.cache_material)
				sets[2] = cached[d.material];
			else {
				sets[2] = slot->materials[changes++];
				write_material(sets[2], d.material);
			}
		}
		bool changed = !j || d.mesh != draws[j - 1].mesh;
		if (!j || (changed && !base)) {
			VkDeviceSize offset = base ? 0 : 60 * d.mesh;
			vkCmdBindVertexBuffers(cmd, 0, 1, &vertices.handle, &offset);
		}
		if (!j || (changed && !first))
			vkCmdBindIndexBuffer(cmd, indices.handle, first ? 0 : 6 * d.mesh, VK_INDEX_TYPE_UINT16);
		uint32_t record = 4 * s->count + d.first;
		uint32_t offset = 0;
		if (c.push)
			vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof record, &record);
		else {
			unsigned page = j / per_page;
			offset        = (j % per_page) * stride;
			if (!offset && !c.cache_frame)
				write_uniform(slot, page);
			sets[1] = slot->uniform_sets[page];
			memcpy((char *)slot->uniforms[page].mapped + offset, &record, sizeof record);
		}
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 4, sets, !c.push, &offset);
		if (c.indirect)
			vkCmdDrawIndexedIndirect(cmd, data.handle, 80 * s->count + j * sizeof(VkDrawIndexedIndirectCommand), 1, sizeof(VkDrawIndexedIndirectCommand));
		else
			vkCmdDrawIndexed(cmd, 3, d.count, first ? 3 * d.mesh : 0, base ? (int32_t)(3 * d.mesh) : 0, 0);
	}
	vkCmdEndRenderPass(cmd);
	uint64_t recorded = SDL_GetTicksNS();
	submit(slot, false);
	slot_index = (slot_index + 1) % SLOTS;
	o->submit  = SDL_GetTicksNS() - recorded;
	o->begin   = begun - start;
	o->pack    = packed - begun;
	o->record  = recorded - packed;
}

#ifdef VRX_BENCH_GROUPING
void grouping_download(void *storage, unsigned offset, const void *expected, unsigned bytes)
{
	Slot           *slot = slots + slot_index;
	VkCommandBuffer cmd  = begin(slot);
	VkMemoryBarrier read = {INFO(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &read, 0, NULL, 0, NULL);
	vkCmdCopyBuffer(cmd, ((vkx_buffer_t *)storage)->handle, download.handle, 1, &(VkBufferCopy){.srcOffset = offset, .size = bytes});
	VkMemoryBarrier ready = {INFO(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &ready, 0, NULL, 0, NULL);
	submit(slot, true);
	REQUIRE(!memcmp(download.mapped, expected, bytes));
}
#endif

static void read_target(uint32_t *pixels, bool native)
{
	Slot           *slot = slots + slot_index;
	VkCommandBuffer cmd  = begin(slot);
	if (!native)
		transition(cmd, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
	vkCmdCopyImageToBuffer(cmd, target.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, download.handle, 1,
	&(VkBufferImageCopy){.imageSubresource = layer, .imageExtent = {WIDTH, HEIGHT, 1}});
	VkMemoryBarrier ready = {INFO(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &ready, 0, NULL, 0, NULL);
	submit(slot, true);
	memcpy(pixels, download.mapped, PIXELS * 4);
}

static void read_image(uint32_t *pixels) { read_target(pixels, false); }

/* Reuse only texture creation, initial transfers and readback. VRX owns
 * every frame submission, pipeline layout, descriptor and target. */
void native_setup(const SceneInput *s, vrx_backend_t *b, vrx_frame_limits_t limits, vrx_buffer_slice_t *geometry)
{
	vrx_vulkan_desc_t desc  = {.context.target.extent = {WIDTH, HEIGHT}, .renderer.limits = limits};
	vkx_t            *state = vkx_open(&desc, false);
	REQUIRE(state);
	state->placement            = s->controls.placement;
	state->extra_staging_budget = (uint64_t)limits.staging_bytes * VRX_FRAMES_IN_FLIGHT;
	REQUIRE(vrx_backend_open(b, &state->base, &limits, 0));
	const vrx_vulkan_context_t *context = vrx_vulkan_backend_context(b);
	device                              = context->gpu.device;
	vkGetPhysicalDeviceMemoryProperties(context->gpu.physical, &memory);
	vkGetDeviceQueue(device, context->gpu.family, 0, &queue);
	create_commands(context->gpu.family);
	target.handle             = context->target.image;
	unsigned        bytes     = PIXELS * 4;
	const uint32_t *code      = native_vert;
	size_t          code_size = sizeof native_vert;
#ifdef VRX_BENCH_GROUPING
	if (s->controls.audit)
		bytes = SDL_max(bytes, 80 * s->count);
	if (logical(s)) {
		code      = grouping_vert;
		code_size = grouping_size;
	}
#endif
	download = buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, CACHED_HOST);
	material_images();
	static vrx_vulkan_pair_t     pairs[MATERIALS];
	static vrx_vulkan_material_t bindings[MATERIALS];
	for (unsigned j = 0; j < MATERIALS; ++j) {
		pairs[j]    = (vrx_vulkan_pair_t){textures[j].view, sampler};
		bindings[j] = (vrx_vulkan_material_t){pairs + j, 1, s->controls.recording ? s->samples + j : NULL};
	}
	static vrx_vulkan_pipeline_t      graphics;
	VkVertexInputAttributeDescription attributes[] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vertex_t, position)}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(vertex_t, color)}};
	REQUIRE(vrx_vulkan_build_pipeline(b, &(vrx_vulkan_pipeline_desc_t){code, code_size, fragment, sizeof fragment, attributes, 2, sizeof(vertex_t), 1, {1, 64, 64}}, &graphics));
	pipeline             = graphics.pipeline;
	*vrx_vulkan_views(b) = (vrx_vulkan_views_t){&graphics, 1, bindings, MATERIALS};
	if (s->resident) {
		vertices = buffer(s->vertices_B, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, LOCAL);
		indices  = buffer(s->indices_B, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, LOCAL);
		upload_geometry(s);
		for (unsigned i = 0; i < 2; ++i) {
			vrx_buffer_desc_t desc = {i ? s->indices_B : s->vertices_B, i ? VRX_BUFFER_INDEX : VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
			REQUIRE(vrx_vulkan_backend_import_buffer(b, i ? indices.handle : vertices.handle, &desc, &geometry[i].buffer));
			geometry[i].byte_size = desc.byte_size;
		}
	}
}

void native_read(uint32_t *pixels) { read_target(pixels, true); }

void native_close(void)
{
	VK(vkDeviceWaitIdle(device));
	vkDestroyCommandPool(device, commands, NULL);
	vkDestroyPipeline(device, pipeline, NULL);
	vkDestroySampler(device, sampler, NULL);
	for (unsigned i = 0; i < MATERIALS; i++)
		free_image(textures[i]);
	if (vertices.handle) {
		free_buffer(vertices);
		free_buffer(indices);
	}
	free_buffer(download);
	for (unsigned i = 0; i < SLOTS; ++i)
		vkDestroyFence(device, slots[i].fence, NULL);
}

static void fini(void)
{
	VK(vkDeviceWaitIdle(device));
	vkDestroyCommandPool(device, commands, NULL);
	vkDestroyPipeline(device, pipeline, NULL);
	vkDestroyPipelineLayout(device, layout, NULL);
	vkDestroyDescriptorPool(device, descriptors, NULL);
	for (unsigned i = 0; i < 4; i++)
		vkDestroyDescriptorSetLayout(device, layouts[i], NULL);
	vkDestroyFramebuffer(device, framebuffer, NULL);
	vkDestroyRenderPass(device, pass, NULL);
	free_image(target);
	vkDestroySampler(device, sampler, NULL);
	for (unsigned i = 0; i < MATERIALS; i++)
		free_image(textures[i]);
	free_buffer(vertices);
	free_buffer(indices);
	free_buffer(download);
	for (unsigned i = 0; i < destinations; i++)
		free_buffer(storage[i]);
	for (unsigned i = 0; i < SLOTS; i++) {
		Slot *slot = slots + i;
		vkDestroyFence(device, slot->fence, NULL);
		free_buffer(slot->upload);
		for (unsigned j = 0; j < pages; j++)
			free_buffer(slot->uniforms[j]);
		free(slot->uniforms);
		free(slot->uniform_sets);
		free(slot->materials);
	}
	free(draws);
	free(scratch);
	vkDestroyDevice(device, NULL);
	vkDestroyInstance(instance, NULL);
}

const Renderer vulkan_renderer = {init, render_scene, read_image, fini};
