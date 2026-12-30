/* Offscreen device isolated from all VRX feature selection and timing layers. */
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdbool.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#define VK(x)   assert((x) == VK_SUCCESS)
#define TYPE(x) .sType = VK_STRUCTURE_TYPE_##x
enum { GROUPS,
	PACK,
	ARRAY,
	MESHLETS };
enum { SIDE   = 256,
	TILES     = 4096,
	MATERIALS = 64,
	TRIANGLES = TILES * 32,
	SLOTS     = 3,
	WARM      = 6,
	N         = 101,
	FRAMES    = WARM + 2 * N };
static const uint32_t vert[] =
#include "GRID.h"
;
static const uint32_t mesh[] =
#include "MESH.h"
;
static const uint32_t packed[] =
#include "PACKED.h"
;
static const uint32_t grouped[] =
#include "GROUPED.h"
;
static const uint32_t array[] =
#include "BINDLESS.h"
;

typedef struct {
	VkBuffer       handle;
	VkDeviceMemory memory;
	void          *bytes;
} Buffer;
typedef struct {
	VkCommandPool   pool;
	VkCommandBuffer cmd;
	VkFence         done;
} Slot;
static Slot                          slots[SLOTS];
static VkInstance                    instance;
static VkPhysicalDevice              physical;
static VkDevice                      device;
static VkQueue                       queue;
static unsigned                      family, mode;
static VkPhysicalDeviceProperties    props;
static uint64_t                      retained;
static Buffer                        palette, geometry, download;
static VkImage                       target;
static VkDeviceMemory                pixels;
static VkImageView                   view;
static VkDescriptorPool              pool;
static VkDescriptorSetLayout         bindings;
static VkDescriptorSet               sets[MATERIALS];
static VkPipelineLayout              layout;
static VkPipeline                    pipeline;
static VkQueryPool                   queries;
static PFN_vkCmdDrawMeshTasksEXT     draw_mesh;
static const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

static uint64_t now(clockid_t clock)
{
	struct timespec time;
	assert(!clock_gettime(clock, &time));
	return time.tv_sec * UINT64_C(1000000000) + time.tv_nsec;
}

static bool open_device(bool audit)
{
	const char       *layer = "VK_LAYER_KHRONOS_validation";
	VkApplicationInfo app   = {TYPE(APPLICATION_INFO), .apiVersion = VK_API_VERSION_1_3};
	VK(vkCreateInstance(&(VkInstanceCreateInfo){TYPE(INSTANCE_CREATE_INFO), .pApplicationInfo = &app, .enabledLayerCount = audit, .ppEnabledLayerNames = &layer}, NULL, &instance));
	uint32_t count = 0;
	VK(vkEnumeratePhysicalDevices(instance, &count, NULL));
	assert(count == 1);
	VK(vkEnumeratePhysicalDevices(instance, &count, &physical));
	vkGetPhysicalDeviceProperties(physical, &props);
	if (props.apiVersion < VK_API_VERSION_1_3)
		return false;
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, NULL);
	VkQueueFamilyProperties families[count];
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families);
	while (family < count && (!(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) || families[family].timestampValidBits != 64))
		family++;
	if (family == count)
		return false;
	bool                                  use_mesh = mode == MESHLETS, indexed = mode == ARRAY;
	const char                           *extension = VK_EXT_MESH_SHADER_EXTENSION_NAME;
	VkPhysicalDeviceMeshShaderFeaturesEXT ms        = {TYPE(PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT)};
	if (use_mesh) {
		VK(vkEnumerateDeviceExtensionProperties(physical, NULL, &count, NULL));
		VkExtensionProperties ext[count];
		VK(vkEnumerateDeviceExtensionProperties(physical, NULL, &count, ext));
		unsigned i = 0;
		while (i < count && strcmp(extension, ext[i].extensionName))
			i++;
		if (i == count)
			return false;
		VkPhysicalDeviceMeshShaderPropertiesEXT limits  = {TYPE(PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT)};
		VkPhysicalDeviceProperties2             details = {TYPE(PHYSICAL_DEVICE_PROPERTIES_2), .pNext = &limits};
		vkGetPhysicalDeviceProperties2(physical, &details);
		if (limits.maxMeshWorkGroupCount[0] < TILES || limits.maxMeshWorkGroupTotalCount < TILES ||
		    limits.maxMeshWorkGroupInvocations < 32 || limits.maxMeshWorkGroupSize[0] < 32 ||
		    limits.maxMeshOutputVertices < 25 || limits.maxMeshOutputPrimitives < 32)
			return false;
		printf("mesh_groups=%u mesh_vertices=%u mesh_primitives=%u\n", limits.maxMeshWorkGroupCount[0], limits.maxMeshOutputVertices, limits.maxMeshOutputPrimitives);
	}
	VkPhysicalDeviceVulkan12Features v12       = {TYPE(PHYSICAL_DEVICE_VULKAN_1_2_FEATURES), .pNext = use_mesh ? &ms : NULL};
	VkPhysicalDeviceVulkan13Features v13       = {TYPE(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES), .pNext = &v12};
	VkPhysicalDeviceFeatures2        supported = {TYPE(PHYSICAL_DEVICE_FEATURES_2), .pNext = &v13};
	vkGetPhysicalDeviceFeatures2(physical, &supported);
	if (!v13.dynamicRendering || (use_mesh && (!ms.meshShader || !v13.maintenance4)) ||
	    (indexed && (!v12.shaderStorageBufferArrayNonUniformIndexing ||
	                 props.limits.maxPerStageDescriptorStorageBuffers < MATERIALS || props.limits.maxDescriptorSetStorageBuffers < MATERIALS)) ||
	    256 % props.limits.minStorageBufferOffsetAlignment)
		return false;
	ms                        = (VkPhysicalDeviceMeshShaderFeaturesEXT){TYPE(PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT), .meshShader = use_mesh};
	v12                       = (VkPhysicalDeviceVulkan12Features){TYPE(PHYSICAL_DEVICE_VULKAN_1_2_FEATURES), .pNext = use_mesh ? &ms : NULL, .shaderStorageBufferArrayNonUniformIndexing = indexed};
	v13                       = (VkPhysicalDeviceVulkan13Features){TYPE(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES), .pNext = &v12, .dynamicRendering = true, .maintenance4 = use_mesh};
	VkDeviceQueueCreateInfo q = {TYPE(DEVICE_QUEUE_CREATE_INFO), .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &(float){1}};
	VK(vkCreateDevice(physical, &(VkDeviceCreateInfo){TYPE(DEVICE_CREATE_INFO), .pNext = &v13, .enabledExtensionCount = use_mesh, .ppEnabledExtensionNames = &extension, .queueCreateInfoCount = 1, .pQueueCreateInfos = &q}, NULL, &device));
	vkGetDeviceQueue(device, family, 0, &queue);
	draw_mesh = (PFN_vkCmdDrawMeshTasksEXT)vkGetDeviceProcAddr(device, "vkCmdDrawMeshTasksEXT");
	assert(!use_mesh || draw_mesh);
	printf("name=%s\nvendor=%u device=%u driver=%u mode=%u nonuniform=%u mesh=%u storage_limit=%u\n", props.deviceName, props.vendorID, props.deviceID, props.driverVersion, mode, v12.shaderStorageBufferArrayNonUniformIndexing, ms.meshShader, props.limits.maxPerStageDescriptorStorageBuffers);
	return true;
}

static VkDeviceMemory allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags)
{
	VkPhysicalDeviceMemoryProperties types;
	vkGetPhysicalDeviceMemoryProperties(physical, &types);
	uint32_t i = 0;
	while (i < types.memoryTypeCount && (!(req.memoryTypeBits & (1u << i)) || (types.memoryTypes[i].propertyFlags & flags) != flags))
		++i;
	assert(i < types.memoryTypeCount);
	VkDeviceMemory m;
	VK(vkAllocateMemory(device, &(VkMemoryAllocateInfo){TYPE(MEMORY_ALLOCATE_INFO), .allocationSize = req.size, .memoryTypeIndex = i}, NULL, &m));
	retained += req.size;
	printf("allocation=%" PRIu64 " flags=%u\n", req.size, types.memoryTypes[i].propertyFlags);
	return m;
}

static Buffer buffer(uint32_t bytes, VkBufferUsageFlags usage)
{
	Buffer b;
	VK(vkCreateBuffer(device, &(VkBufferCreateInfo){TYPE(BUFFER_CREATE_INFO), .size = bytes, .usage = usage}, NULL, &b.handle));
	VkMemoryRequirements req;
	vkGetBufferMemoryRequirements(device, b.handle, &req);
	b.memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	VK(vkBindBufferMemory(device, b.handle, b.memory, 0));
	VK(vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.bytes));
	return b;
}

static void resources(bool audit)
{
	VkImageCreateInfo image = {TYPE(IMAGE_CREATE_INFO), .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UINT, .extent = {SIDE, SIDE, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
	VK(vkCreateImage(device, &image, NULL, &target));
	VkMemoryRequirements req;
	vkGetImageMemoryRequirements(device, target, &req);
	pixels = allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	VK(vkBindImageMemory(device, target, pixels, 0));
	VK(vkCreateImageView(device, &(VkImageViewCreateInfo){TYPE(IMAGE_VIEW_CREATE_INFO), .viewType = VK_IMAGE_VIEW_TYPE_2D, .image = target, .format = image.format, .subresourceRange = range}, NULL, &view));
	if (audit)
		download = buffer(SIDE * SIDE * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
	palette = buffer(TILES * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	for (unsigned i = 0; i < TILES; i++)
		((uint32_t *)palette.bytes)[i] = i / 64 + 1;
	bool local    = mode == MESHLETS;
	geometry      = buffer(TRIANGLES * (local ? 4 : 12), local ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT : VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
	uint32_t *dst = geometry.bytes;
	for (unsigned i = 0; i < TRIANGLES; i++) {
		unsigned quad = (i / 2) % 16, base = 5 * (quad / 4) + quad % 4;
		unsigned a = base, b = base + (i % 2 ? 6 : 1), c = base + (i % 2 ? 5 : 6);
		if (local)
			dst[i] = a | (b << 8) | (c << 16);
		else {
			unsigned origin = i / 32 * 25;
			dst[3 * i]      = origin + a;
			dst[3 * i + 1]  = origin + b;
			dst[3 * i + 2]  = origin + c;
		}
	}
	unsigned                     count = mode == GROUPS ? MATERIALS : 1, width = mode == ARRAY ? MATERIALS : 1;
	VkDescriptorSetLayoutBinding entries[] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, width, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}, {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_MESH_BIT_EXT, NULL}};
	VK(vkCreateDescriptorSetLayout(device, &(VkDescriptorSetLayoutCreateInfo){TYPE(DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .bindingCount = 1 + local, .pBindings = entries}, NULL, &bindings));
	VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, count * width + local};
	VK(vkCreateDescriptorPool(device, &(VkDescriptorPoolCreateInfo){TYPE(DESCRIPTOR_POOL_CREATE_INFO), .maxSets = count, .poolSizeCount = 1, .pPoolSizes = &size}, NULL, &pool));
	for (unsigned i = 0; i < count; i++) {
		VK(vkAllocateDescriptorSets(device, &(VkDescriptorSetAllocateInfo){TYPE(DESCRIPTOR_SET_ALLOCATE_INFO), .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &bindings}, sets + i));
		VkDescriptorBufferInfo colors[MATERIALS];
		for (unsigned j = 0; j < width; j++)
			colors[j] = (VkDescriptorBufferInfo){palette.handle, (i + j) * 256, count * width == 1 ? TILES * 4 : 256};
		VkDescriptorBufferInfo triangles = {geometry.handle, 0, VK_WHOLE_SIZE};
		VkWriteDescriptorSet   writes[]  = {
        {TYPE(WRITE_DESCRIPTOR_SET), .dstSet = sets[i], .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = width, .pBufferInfo = colors},
        {TYPE(WRITE_DESCRIPTOR_SET), .dstSet = sets[i], .dstBinding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .pBufferInfo = &triangles}};
		vkUpdateDescriptorSets(device, 1 + local, writes, 0, NULL);
	}
}

static VkPipelineShaderStageCreateInfo stage(VkShaderStageFlagBits kind, const uint32_t *words, size_t bytes)
{
	VkShaderModule shader;
	VK(vkCreateShaderModule(device, &(VkShaderModuleCreateInfo){TYPE(SHADER_MODULE_CREATE_INFO), .codeSize = bytes, .pCode = words}, NULL, &shader));
	return (VkPipelineShaderStageCreateInfo){TYPE(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = kind, .module = shader, .pName = "main"};
}

static void prepare(void)
{
	VK(vkCreatePipelineLayout(device, &(VkPipelineLayoutCreateInfo){TYPE(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = 1, .pSetLayouts = &bindings}, NULL, &layout));
	bool                            local     = mode == MESHLETS;
	VkPipelineShaderStageCreateInfo shaders[] = {
	local ? stage(VK_SHADER_STAGE_MESH_BIT_EXT, mesh, sizeof mesh) : stage(VK_SHADER_STAGE_VERTEX_BIT, vert, sizeof vert),
	mode == GROUPS ? stage(VK_SHADER_STAGE_FRAGMENT_BIT, grouped, sizeof grouped) : mode == ARRAY ? stage(VK_SHADER_STAGE_FRAGMENT_BIT, array, sizeof array) :
	                                                                                                stage(VK_SHADER_STAGE_FRAGMENT_BIT, packed, sizeof packed)};
	VkFormat                               format    = VK_FORMAT_R8G8B8A8_UINT;
	VkPipelineRenderingCreateInfo          rendering = {TYPE(PIPELINE_RENDERING_CREATE_INFO), .colorAttachmentCount = 1, .pColorAttachmentFormats = &format};
	VkPipelineVertexInputStateCreateInfo   vertex    = {TYPE(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO)};
	VkPipelineInputAssemblyStateCreateInfo assembly  = {TYPE(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO), .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
	VkPipelineViewportStateCreateInfo      viewport  = {TYPE(PIPELINE_VIEWPORT_STATE_CREATE_INFO), .viewportCount = 1, .pViewports = &(VkViewport){0, 0, SIDE, SIDE, 0, 1}, .scissorCount = 1, .pScissors = &(VkRect2D){.extent = {SIDE, SIDE}}};
	VkPipelineRasterizationStateCreateInfo raster    = {TYPE(PIPELINE_RASTERIZATION_STATE_CREATE_INFO), .lineWidth = 1};
	VkPipelineMultisampleStateCreateInfo   samples   = {TYPE(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO), .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
	VkPipelineColorBlendStateCreateInfo    blend     = {TYPE(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO), .attachmentCount = 1, .pAttachments = &(VkPipelineColorBlendAttachmentState){.colorWriteMask = 15}};
	VkGraphicsPipelineCreateInfo           info      = {TYPE(GRAPHICS_PIPELINE_CREATE_INFO), .pNext = &rendering, .stageCount = 2, .pStages = shaders, .layout = layout, .pVertexInputState = local ? NULL : &vertex, .pInputAssemblyState = local ? NULL : &assembly, .pViewportState = &viewport, .pRasterizationState = &raster, .pMultisampleState = &samples, .pColorBlendState = &blend};
	VK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));
	for (unsigned j = 0; j < 2; j++)
		vkDestroyShaderModule(device, shaders[j].module, NULL);
	VK(vkCreateQueryPool(device, &(VkQueryPoolCreateInfo){TYPE(QUERY_POOL_CREATE_INFO), .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 * FRAMES}, NULL, &queries));
	for (unsigned j = 0; j < SLOTS; j++) {
		Slot *s = slots + j;
		VK(vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){TYPE(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = family}, NULL, &s->pool));
		VK(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){TYPE(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = s->pool, .commandBufferCount = 1}, &s->cmd));
		VK(vkCreateFence(device, &(VkFenceCreateInfo){TYPE(FENCE_CREATE_INFO), .flags = VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &s->done));
	}
}

typedef struct {
	uint64_t wall, record, submit;
} Sample;
static Sample frame(unsigned i, bool drain, bool audit)
{
	Slot    *s     = slots + i % SLOTS;
	uint64_t start = now(CLOCK_MONOTONIC);
	VK(vkWaitForFences(device, 1, &s->done, VK_TRUE, UINT64_MAX));
	VK(vkResetFences(device, 1, &s->done));
	uint64_t begin = now(CLOCK_MONOTONIC);
	VK(vkResetCommandPool(device, s->pool, 0));
	VkCommandBuffer cmd = s->cmd;
	VK(vkBeginCommandBuffer(cmd, &(VkCommandBufferBeginInfo){TYPE(COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
	vkCmdResetQueryPool(cmd, queries, 2 * i, 2);
	vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, 2 * i);
	VkImageMemoryBarrier barrier = {TYPE(IMAGE_MEMORY_BARRIER), .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = target, .subresourceRange = range, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
	VkRenderingAttachmentInfo color = {TYPE(RENDERING_ATTACHMENT_INFO), .imageView = view, .imageLayout = barrier.newLayout, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
	vkCmdBeginRendering(cmd, &(VkRenderingInfo){TYPE(RENDERING_INFO), .renderArea.extent = {SIDE, SIDE}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &color});
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
	if (mode != MESHLETS)
		vkCmdBindIndexBuffer(cmd, geometry.handle, 0, VK_INDEX_TYPE_UINT32);
	unsigned draws = mode == GROUPS ? MATERIALS : 1;
	for (unsigned j = 0; j < draws; j++) {
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, sets + j, 0, NULL);
		if (mode == MESHLETS)
			draw_mesh(cmd, TILES, 1, 1);
		else
			vkCmdDrawIndexed(cmd, TRIANGLES * 3 / draws, 1, j * (TRIANGLES * 3 / draws), 0, 0);
	}
	vkCmdEndRendering(cmd);
	vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 2 * i + 1);
	if (audit) {
		barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
		barrier.oldLayout     = barrier.newLayout;
		barrier.newLayout     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
		vkCmdCopyImageToBuffer(cmd, target, barrier.newLayout, download.handle, 1, &(VkBufferImageCopy){.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {SIDE, SIDE, 1}});
		VkMemoryBarrier host = {TYPE(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
	}
	VK(vkEndCommandBuffer(cmd));
	uint64_t recorded = now(CLOCK_MONOTONIC);
	VK(vkQueueSubmit(queue, 1, &(VkSubmitInfo){TYPE(SUBMIT_INFO), .commandBufferCount = 1, .pCommandBuffers = &cmd}, s->done));
	uint64_t submitted = now(CLOCK_MONOTONIC);
	if (drain)
		VK(vkQueueWaitIdle(queue));
	if (audit) {
		const unsigned char *p = download.bytes;
		for (unsigned y = 0; y < SIDE; y++)
			for (unsigned x = 0; x < SIDE; x++, p += 4)
				assert(p[0] == y / 4 + 1 && p[1] == x / 4 && p[2] == x % 4 && p[3] == y % 4);
	}
	return (Sample){now(CLOCK_MONOTONIC) - start, recorded - begin, submitted - recorded};
}

static void release(void)
{
	for (unsigned i = 0; i < SLOTS; i++) {
		vkDestroyCommandPool(device, slots[i].pool, NULL);
		vkDestroyFence(device, slots[i].done, NULL);
	}
	vkDestroyQueryPool(device, queries, NULL);
	vkDestroyPipeline(device, pipeline, NULL);
	vkDestroyPipelineLayout(device, layout, NULL);
	vkDestroyDescriptorPool(device, pool, NULL);
	vkDestroyDescriptorSetLayout(device, bindings, NULL);
	vkDestroyImageView(device, view, NULL);
	vkDestroyImage(device, target, NULL);
	vkFreeMemory(device, pixels, NULL);
	Buffer buffers[] = {palette, geometry, download};
	for (unsigned i = 0; i < 3; i++)
		if (buffers[i].handle) {
			vkUnmapMemory(device, buffers[i].memory);
			vkDestroyBuffer(device, buffers[i].handle, NULL);
			vkFreeMemory(device, buffers[i].memory, NULL);
		}
	vkDestroyDevice(device, NULL);
	vkDestroyInstance(instance, NULL);
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	mode       = atoi(argv[1]);
	bool audit = atoi(argv[2]);
	assert(mode <= MESHLETS);
	uint64_t start = now(CLOCK_MONOTONIC);
	if (!open_device(audit)) {
		fprintf(stderr, "unsupported isolated mode %u\n", mode);
		vkDestroyInstance(instance, NULL);
		return 77;
	}
	resources(audit);
	prepare();
	printf("setup=%" PRIu64 " retained=%" PRIu64 " triangles=%u draws=%u\n", now(CLOCK_MONOTONIC) - start, retained, TRIANGLES, mode == GROUPS ? MATERIALS : 1);
	if (audit) {
		for (unsigned i = 0; i < 12; i++)
			frame(i, true, true);
		puts("images=12");
	} else {
		Sample samples[FRAMES];
		for (unsigned i = 0; i < WARM; i++)
			samples[i] = frame(i, false, false);
		VK(vkQueueWaitIdle(queue));
		for (unsigned drain = 0; drain < 2; drain++) {
			uint64_t begin = now(CLOCK_MONOTONIC), cpu = now(CLOCK_PROCESS_CPUTIME_ID);
			for (unsigned j = 0; j < N; j++) {
				unsigned i = WARM + drain * N + j;
				samples[i] = frame(i, drain, false);
			}
			VK(vkQueueWaitIdle(queue));
			uint64_t elapsed = now(CLOCK_MONOTONIC) - begin;
			printf("drained=%u elapsed=%" PRIu64 " cpu=%" PRIu64 "\n", drain, elapsed, now(CLOCK_PROCESS_CPUTIME_ID) - cpu);
		}
		uint64_t ticks[2 * FRAMES];
		VK(vkGetQueryPoolResults(device, queries, 0, 2 * FRAMES, sizeof ticks, ticks, 8, VK_QUERY_RESULT_64_BIT));
		for (unsigned i = 0; i < FRAMES; i++)
			printf("step=%u record=%" PRIu64 " submit=%" PRIu64 " wall=%" PRIu64 " gpu=%" PRIu64 "\n", i, samples[i].record, samples[i].submit, samples[i].wall, (uint64_t)((ticks[2 * i + 1] - ticks[2 * i]) * props.limits.timestampPeriod));
		struct rusage usage;
		assert(!getrusage(RUSAGE_SELF, &usage));
		printf("rss=%ld\n", usage.ru_maxrss * 1024);
	}
	release();
}
