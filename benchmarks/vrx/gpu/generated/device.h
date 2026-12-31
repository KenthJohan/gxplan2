/* Shared Vulkan profile, compatible graphics state and indexed layouts. */
#include <vulkan/vulkan.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TYPE(x)     .sType = VK_STRUCTURE_TYPE_##x
#define VK(call)    check_result(#call, (call))
#define GRAPHICS    (VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT)
#define DGC         VK_EXT_DEVICE_GENERATED_COMMANDS_EXTENSION_NAME
#define MAINTENANCE VK_KHR_MAINTENANCE_5_EXTENSION_NAME

static const uint32_t vertex[] =
#include "runs_vert.h"
;
static const uint32_t fragment[] =
#include "fragment_spv.h"
;

typedef enum { CHECK_LAYOUTS,
	CHECK_EXECUTION,
	MEASURE } Mode;
static uint32_t                                             timestamp_bits;
static float                                                timestamp_period;
static VkDevice                                             device;
static VkPhysicalDeviceDeviceGeneratedCommandsPropertiesEXT limits = {TYPE(PHYSICAL_DEVICE_DEVICE_GENERATED_COMMANDS_PROPERTIES_EXT)};
static VkPipelineLayout                                     layout;
static PFN_vkCreateIndirectCommandsLayoutEXT                create_layout;
static PFN_vkDestroyIndirectCommandsLayoutEXT               destroy_layout;
static PFN_vkGetGeneratedCommandsMemoryRequirementsEXT      requirements;
static PFN_vkCreateIndirectExecutionSetEXT                  create_set;
static PFN_vkUpdateIndirectExecutionSetPipelineEXT          update_set;
static PFN_vkDestroyIndirectExecutionSetEXT                 destroy_set;
static unsigned                                             errors;
static uint32_t                                             family, max_draws;
static bool                                                 multi_draw, first_instance, indirect_count;
static VkPhysicalDeviceMemoryProperties                     memory_types;
static VkDescriptorSetLayout                                graphics_sets[3];

static void check_result(const char *call, VkResult result)
{
	if (result != VK_SUCCESS) {
		fprintf(stderr, "%s returned %d\n", call, result);
		exit(1);
	}
}

static VKAPI_ATTR VkBool32 VKAPI_CALL validation(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT *data, void *user)
{
	(void)type;
	(void)user;
	fprintf(stderr, "%s\n", data->pMessage);
	if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
		errors++;
	return VK_FALSE;
}

static PFN_vkVoidFunction entry(const char *name)
{
	PFN_vkVoidFunction fn = vkGetDeviceProcAddr(device, name);
	if (!fn) {
		fprintf(stderr, "Missing device entry point %s\n", name);
		exit(1);
	}
	return fn;
}

static void inventory(void)
{
	printf("commands=%#x pipelineBinding=%#x shaderBinding=%#x inputModes=%#x\n",
	limits.supportedIndirectCommandsShaderStages, limits.supportedIndirectCommandsShaderStagesPipelineBinding,
	limits.supportedIndirectCommandsShaderStagesShaderBinding, limits.supportedIndirectCommandsInputModes);
	printf("tokens=%u offset=%u stride=%u sequences=%u pipelines=%u shaders=%u countToken=%u transformFeedback=%u\n",
	limits.maxIndirectCommandsTokenCount, limits.maxIndirectCommandsTokenOffset, limits.maxIndirectCommandsIndirectStride,
	limits.maxIndirectSequenceCount, limits.maxIndirectPipelineCount, limits.maxIndirectShaderObjectCount,
	limits.deviceGeneratedCommandsMultiDrawIndirectCount, limits.deviceGeneratedCommandsTransformFeedback);
}

static bool open_device(VkPhysicalDevice physical, bool verify)
{
	VkPhysicalDeviceProperties props;
	vkGetPhysicalDeviceProperties(physical, &props);
	printf("device=%s\nvendor=%#x id=%#x type=%d api=%u.%u.%u maxDrawIndirectCount=%u\n",
	props.deviceName, props.vendorID, props.deviceID, props.deviceType, VK_API_VERSION_MAJOR(props.apiVersion),
	VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion), props.limits.maxDrawIndirectCount);
	if (props.apiVersion < VK_API_VERSION_1_3)
		return false;

	uint32_t n, revision = 0, maintenance = 0;
	VK(vkEnumerateDeviceExtensionProperties(physical, NULL, &n, NULL));
	VkExtensionProperties extensions[n + 1];
	VK(vkEnumerateDeviceExtensionProperties(physical, NULL, &n, extensions));
	for (uint32_t i = 0; i < n; ++i) {
		if (!strcmp(extensions[i].extensionName, DGC))
			revision = extensions[i].specVersion;
		if (!strcmp(extensions[i].extensionName, MAINTENANCE))
			maintenance = extensions[i].specVersion;
	}
	VkPhysicalDeviceDriverProperties driver  = {TYPE(PHYSICAL_DEVICE_DRIVER_PROPERTIES), .pNext = revision ? &limits : NULL};
	VkPhysicalDeviceProperties2      details = {TYPE(PHYSICAL_DEVICE_PROPERTIES_2), .pNext = &driver};
	vkGetPhysicalDeviceProperties2(physical, &details);
	printf("driver=%s %s\n%s=%u %s=%u\n", driver.driverName, driver.driverInfo, DGC, revision, MAINTENANCE, maintenance);
	if (revision)
		inventory();
	if (!revision || !maintenance)
		return false;

	VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT dgc       = {TYPE(PHYSICAL_DEVICE_DEVICE_GENERATED_COMMANDS_FEATURES_EXT)};
	VkPhysicalDeviceMaintenance5FeaturesKHR            flags     = {TYPE(PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR), .pNext = &dgc};
	VkPhysicalDeviceVulkan13Features                   v13       = {TYPE(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES), .pNext = &flags};
	VkPhysicalDeviceVulkan12Features                   v12       = {TYPE(PHYSICAL_DEVICE_VULKAN_1_2_FEATURES), .pNext = &v13};
	VkPhysicalDeviceVulkan11Features                   v11       = {TYPE(PHYSICAL_DEVICE_VULKAN_1_1_FEATURES), .pNext = &v12};
	VkPhysicalDeviceFeatures2                          available = {TYPE(PHYSICAL_DEVICE_FEATURES_2), .pNext = &v11};
	vkGetPhysicalDeviceFeatures2(physical, &available);
	if (verify && (!v11.shaderDrawParameters || !v12.timelineSemaphore))
		return false;
	printf("supported dgc=%u dynamicLayout=%u maintenance5=%u address=%u rendering=%u firstInstance=%u multiDraw=%u drawCount=%u\n",
	dgc.deviceGeneratedCommands, dgc.dynamicGeneratedPipelineLayout, flags.maintenance5, v12.bufferDeviceAddress,
	v13.dynamicRendering, available.features.drawIndirectFirstInstance, available.features.multiDrawIndirect, v12.drawIndirectCount);
	if (!dgc.deviceGeneratedCommands || !flags.maintenance5 || !v12.bufferDeviceAddress || !v13.dynamicRendering ||
	    (limits.supportedIndirectCommandsShaderStages & GRAPHICS) != GRAPHICS)
		return false;

	vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, NULL);
	VkQueueFamilyProperties families[n];
	vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, families);
	VkQueueFlags required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	family                = 0;
	while (family < n && (families[family].queueFlags & required) != required)
		++family;
	if (family == n) {
		puts("unsupported queue=graphics+compute");
		return false;
	}

	timestamp_bits   = families[family].timestampValidBits;
	timestamp_period = props.limits.timestampPeriod;

	/* Do not pass queried feature chains through to vkCreateDevice. */
	VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT generated = {TYPE(PHYSICAL_DEVICE_DEVICE_GENERATED_COMMANDS_FEATURES_EXT), .deviceGeneratedCommands = true};
	VkPhysicalDeviceMaintenance5FeaturesKHR            m5        = {TYPE(PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR), .pNext = &generated, .maintenance5 = true};
	VkPhysicalDeviceVulkan13Features                   rendering = {TYPE(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES), .pNext = &m5, .dynamicRendering = true};
	VkPhysicalDeviceVulkan12Features                   address   = {TYPE(PHYSICAL_DEVICE_VULKAN_1_2_FEATURES), .pNext = &rendering, .bufferDeviceAddress = true, .drawIndirectCount = v12.drawIndirectCount, .timelineSemaphore = verify};
	VkPhysicalDeviceVulkan11Features                   draw_id   = {TYPE(PHYSICAL_DEVICE_VULKAN_1_1_FEATURES), .pNext = &address, .shaderDrawParameters = verify};
	VkPhysicalDeviceFeatures                           indirect  = {.drawIndirectFirstInstance = available.features.drawIndirectFirstInstance, .multiDrawIndirect = available.features.multiDrawIndirect};
	VkDeviceQueueCreateInfo                            queue     = {TYPE(DEVICE_QUEUE_CREATE_INFO), .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &(float){1}};
	const char                                        *names[]   = {DGC, MAINTENANCE};
	VkDeviceCreateInfo                                 info      = {TYPE(DEVICE_CREATE_INFO), .pNext = verify ? (void *)&draw_id : (void *)&address, .pEnabledFeatures = &indirect, .queueCreateInfoCount = 1, .pQueueCreateInfos = &queue, .enabledExtensionCount = 2, .ppEnabledExtensionNames = names};
	VK(vkCreateDevice(physical, &info, NULL, &device));
	printf("enabled dgc=%u dynamicLayout=%u maintenance5=%u address=%u rendering=%u firstInstance=%u multiDraw=%u drawCount=%u family=%u\n",
	generated.deviceGeneratedCommands, generated.dynamicGeneratedPipelineLayout, m5.maintenance5, address.bufferDeviceAddress,
	rendering.dynamicRendering, indirect.drawIndirectFirstInstance, indirect.multiDrawIndirect, address.drawIndirectCount, family);

	create_layout  = (PFN_vkCreateIndirectCommandsLayoutEXT)entry("vkCreateIndirectCommandsLayoutEXT");
	destroy_layout = (PFN_vkDestroyIndirectCommandsLayoutEXT)entry("vkDestroyIndirectCommandsLayoutEXT");
	requirements   = (PFN_vkGetGeneratedCommandsMemoryRequirementsEXT)entry("vkGetGeneratedCommandsMemoryRequirementsEXT");
	create_set     = (PFN_vkCreateIndirectExecutionSetEXT)entry("vkCreateIndirectExecutionSetEXT");
	update_set     = (PFN_vkUpdateIndirectExecutionSetPipelineEXT)entry("vkUpdateIndirectExecutionSetPipelineEXT");
	destroy_set    = (PFN_vkDestroyIndirectExecutionSetEXT)entry("vkDestroyIndirectExecutionSetEXT");
	entry("vkCmdPreprocessGeneratedCommandsEXT");
	entry("vkCmdExecuteGeneratedCommandsEXT");
	if (address.drawIndirectCount)
		entry("vkCmdDrawIndexedIndirectCount");
	max_draws      = props.limits.maxDrawIndirectCount;
	multi_draw     = indirect.multiDrawIndirect;
	first_instance = indirect.drawIndirectFirstInstance;
	indirect_count = address.drawIndirectCount;
	vkGetPhysicalDeviceMemoryProperties(physical, &memory_types);
	puts("entryPoints=ok");
	if (verify)
		printf("drawParameters=%u timeline=%u\n", draw_id.shaderDrawParameters, address.timelineSemaphore);
	return true;
}

static VkDescriptorSetLayout bindings(VkDescriptorType type, VkShaderStageFlags stages, uint32_t count)
{
	VkDescriptorSetLayoutBinding slots[count];
	for (uint32_t i = 0; i < count; ++i)
		slots[i] = (VkDescriptorSetLayoutBinding){i, type, 1, stages, NULL};
	VkDescriptorSetLayout result;
	VK(vkCreateDescriptorSetLayout(device, &(VkDescriptorSetLayoutCreateInfo){TYPE(DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .bindingCount = count, .pBindings = slots}, NULL, &result));
	return result;
}

static VkShaderModule module(const uint32_t *code, size_t size)
{
	VkShaderModule shader;
	VK(vkCreateShaderModule(device, &(VkShaderModuleCreateInfo){TYPE(SHADER_MODULE_CREATE_INFO), .codeSize = size, .pCode = code}, NULL, &shader));
	return shader;
}

typedef struct {
	const uint32_t             *vert, *frag;
	size_t                      vert_size, frag_size;
	const VkSpecializationInfo *specialization;
} Shaders;
static const Shaders ordinary = {vertex, fragment, sizeof vertex, sizeof fragment, NULL};

static VkPipeline pipeline(bool bindable, Shaders code)
{
	VkPipelineShaderStageCreateInfo stages[] = {
	{TYPE(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = module(code.vert, code.vert_size), .pName = "main"},
	{TYPE(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = module(code.frag, code.frag_size), .pSpecializationInfo = code.specialization, .pName = "main"}};
	VkVertexInputBindingDescription      binding   = {0, 8, VK_VERTEX_INPUT_RATE_VERTEX};
	VkVertexInputAttributeDescription    attribute = {0, 0, VK_FORMAT_R32G32_SFLOAT, 0};
	VkPipelineVertexInputStateCreateInfo input     = {
    TYPE(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO), .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &binding,
	    .vertexAttributeDescriptionCount = 1, .pVertexAttributeDescriptions = &attribute};
	VkPipelineInputAssemblyStateCreateInfo assembly  = {TYPE(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO), .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
	VkPipelineViewportStateCreateInfo      viewport  = {TYPE(PIPELINE_VIEWPORT_STATE_CREATE_INFO), .viewportCount = 1, .scissorCount = 1};
	VkPipelineRasterizationStateCreateInfo raster    = {TYPE(PIPELINE_RASTERIZATION_STATE_CREATE_INFO), .lineWidth = 1};
	VkPipelineMultisampleStateCreateInfo   samples   = {TYPE(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO), .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
	VkPipelineColorBlendAttachmentState    color     = {.colorWriteMask = 0xf};
	VkPipelineColorBlendStateCreateInfo    blend     = {TYPE(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO), .attachmentCount = 1, .pAttachments = &color};
	VkDynamicState                         states[]  = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
	VkPipelineDynamicStateCreateInfo       dynamic   = {TYPE(PIPELINE_DYNAMIC_STATE_CREATE_INFO), .dynamicStateCount = 3, .pDynamicStates = states};
	VkPipelineCreateFlags2CreateInfoKHR    flags     = {TYPE(PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR), .flags = VK_PIPELINE_CREATE_2_INDIRECT_BINDABLE_BIT_EXT};
	VkPipelineRenderingCreateInfo          rendering = {TYPE(PIPELINE_RENDERING_CREATE_INFO), .pNext = bindable ? &flags : NULL, .colorAttachmentCount = 1, .pColorAttachmentFormats = &(VkFormat){VK_FORMAT_R8G8B8A8_UNORM}};
	VkGraphicsPipelineCreateInfo           info      = {
    TYPE(GRAPHICS_PIPELINE_CREATE_INFO),
	               .pNext               = &rendering,
	               .stageCount          = 2,
	               .pStages             = stages,
	               .pVertexInputState   = &input,
	               .pInputAssemblyState = &assembly,
	               .pViewportState      = &viewport,
	               .pRasterizationState = &raster,
	               .pMultisampleState   = &samples,
	               .pColorBlendState    = &blend,
	               .pDynamicState       = &dynamic,
	               .layout              = layout};
	VkPipeline result;
	VK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, NULL, &result));
	for (unsigned i = 0; i < 2; ++i)
		vkDestroyShaderModule(device, stages[i].module, NULL);
	return result;
}

static bool count_capacity(uint32_t sequences, uint32_t draws)
{
	return sequences && sequences <= limits.maxIndirectSequenceCount && draws && draws <= max_draws &&
	       (uint64_t)sequences * draws < (1u << 24);
}

static VkIndirectCommandsLayoutEXT command_layout(bool select, VkIndirectCommandsInputModeFlagBitsEXT mode, bool counted,
uint32_t sequences, uint32_t draws, uint32_t *bytes, VkIndirectCommandsLayoutUsageFlagsEXT flags, bool report)
{
	VkIndirectCommandsLayoutTokenEXT       tokens[4];
	uint32_t                               n = 0, stride = 0;
	VkIndirectCommandsExecutionSetTokenEXT selection = {VK_INDIRECT_EXECUTION_SET_INFO_TYPE_PIPELINES_EXT, GRAPHICS};
	VkIndirectCommandsVertexBufferTokenEXT vertices  = {.vertexBindingUnit = 0};
	VkIndirectCommandsIndexBufferTokenEXT  indices   = {.mode = mode};
	if (select) {
		tokens[n++] = (VkIndirectCommandsLayoutTokenEXT){TYPE(INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT), .type = VK_INDIRECT_COMMANDS_TOKEN_TYPE_EXECUTION_SET_EXT, .data.pExecutionSet = &selection};
		stride += sizeof(uint32_t);
	}
	if (mode) {
		if (!(limits.supportedIndirectCommandsInputModes & mode)) {
			puts("unsupported=inputMode");
			return VK_NULL_HANDLE;
		}
		tokens[n++] = (VkIndirectCommandsLayoutTokenEXT){TYPE(INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT), .type = VK_INDIRECT_COMMANDS_TOKEN_TYPE_VERTEX_BUFFER_EXT, .data.pVertexBuffer = &vertices, .offset = stride};
		stride += sizeof(VkBindVertexBufferIndirectCommandEXT);
		tokens[n++] = (VkIndirectCommandsLayoutTokenEXT){TYPE(INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT), .type = VK_INDIRECT_COMMANDS_TOKEN_TYPE_INDEX_BUFFER_EXT, .data.pIndexBuffer = &indices, .offset = stride};
		stride += sizeof(VkBindIndexBufferIndirectCommandEXT);
	}
	if (counted && !limits.deviceGeneratedCommandsMultiDrawIndirectCount) {
		puts("unsupported=countToken");
		return VK_NULL_HANDLE;
	}
	tokens[n++] = (VkIndirectCommandsLayoutTokenEXT){TYPE(INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT), .type = counted ? VK_INDIRECT_COMMANDS_TOKEN_TYPE_DRAW_INDEXED_COUNT_EXT : VK_INDIRECT_COMMANDS_TOKEN_TYPE_DRAW_INDEXED_EXT, .offset = stride};
	stride += counted ? sizeof(VkDrawIndirectCountIndirectCommandEXT) : sizeof(VkDrawIndexedIndirectCommand);
	*bytes = stride;
	if (report) {
		printf("tokens=%u tokenTypes=", n);
		for (uint32_t i = 0; i < n; ++i)
			printf("%s%u", i ? "," : "", tokens[i].type);
		printf(" offsets=");
		for (uint32_t i = 0; i < n; ++i)
			printf("%s%u", i ? "," : "", tokens[i].offset);
		printf(" stride=%u maxSequences=%u maxDraws=%u ", stride, sequences, draws);
	}
	if (n > limits.maxIndirectCommandsTokenCount || tokens[n - 1].offset > limits.maxIndirectCommandsTokenOffset ||
	    stride > limits.maxIndirectCommandsIndirectStride || !sequences || sequences > limits.maxIndirectSequenceCount ||
	    (counted && !count_capacity(sequences, draws))) {
		puts("unsupported=limits");
		return VK_NULL_HANDLE;
	}
	VkIndirectCommandsLayoutCreateInfoEXT info = {TYPE(INDIRECT_COMMANDS_LAYOUT_CREATE_INFO_EXT), .flags = flags, .shaderStages = GRAPHICS, .indirectStride = stride, .pipelineLayout = layout, .tokenCount = n, .pTokens = tokens};
	VkIndirectCommandsLayoutEXT           commands;
	VK(create_layout(device, &info, NULL, &commands));
	if (report)
		printf("stages=%#x setStages=%#x ", info.shaderStages, select ? tokens[0].data.pExecutionSet->shaderStages : 0);
	return commands;
}
static VkIndirectExecutionSetEXT pipeline_set(VkPipeline first, VkPipeline second, uint32_t capacity)
{
	VkIndirectExecutionSetPipelineInfoEXT pipelines = {TYPE(INDIRECT_EXECUTION_SET_PIPELINE_INFO_EXT), .initialPipeline = first, .maxPipelineCount = capacity};
	VkIndirectExecutionSetCreateInfoEXT   info      = {TYPE(INDIRECT_EXECUTION_SET_CREATE_INFO_EXT), .type = VK_INDIRECT_EXECUTION_SET_INFO_TYPE_PIPELINES_EXT, .info.pPipelineInfo = &pipelines};
	VkIndirectExecutionSetEXT             set;
	VK(create_set(device, &info, NULL, &set));
	VkWriteIndirectExecutionSetPipelineEXT write = {TYPE(WRITE_INDIRECT_EXECUTION_SET_PIPELINE_EXT), .index = pipelines.maxPipelineCount - 1, .pipeline = second};
	update_set(device, set, 1, &write);
	return set;
}

static int run(void (*experiment)(void), Mode mode)
{
	const char                        *layer = "VK_LAYER_KHRONOS_validation", *utils = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
	VkDebugUtilsMessengerCreateInfoEXT debug = {
	TYPE(DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT),
	.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
	.messageType     = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
	.pfnUserCallback = validation};
	VkApplicationInfo    app  = {TYPE(APPLICATION_INFO), .apiVersion = VK_API_VERSION_1_3};
	VkInstanceCreateInfo info = {TYPE(INSTANCE_CREATE_INFO), .pNext = &debug, .pApplicationInfo = &app, .enabledLayerCount = 1, .ppEnabledLayerNames = &layer, .enabledExtensionCount = 1, .ppEnabledExtensionNames = &utils};
	VkInstance           instance;
	if (mode == MEASURE)
		info = (VkInstanceCreateInfo){TYPE(INSTANCE_CREATE_INFO), .pApplicationInfo = &app};
	VK(vkCreateInstance(&info, NULL, &instance));
	PFN_vkCreateDebugUtilsMessengerEXT  create  = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT");
	PFN_vkDestroyDebugUtilsMessengerEXT destroy = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT");
	VkDebugUtilsMessengerEXT            messenger;
	if (mode != MEASURE)
		VK(create(instance, &debug, NULL, &messenger));
	printf("validation=%s headers=%u requested=1.3\n", mode == MEASURE ? "off" : layer, VK_HEADER_VERSION);
	uint32_t n;
	VK(vkEnumeratePhysicalDevices(instance, &n, NULL));
	if (n != 1) {
		fprintf(stderr, "Expected one Vulkan device, found %u. Select a single ICD with VK_DRIVER_FILES.\n", n);
		if (mode != MEASURE)
			destroy(instance, messenger, NULL);
		vkDestroyInstance(instance, NULL);
		return 1;
	}
	VkPhysicalDevice physical;
	VK(vkEnumeratePhysicalDevices(instance, &n, &physical));
	bool supported = open_device(physical, mode == CHECK_EXECUTION);
	if (supported) {
		graphics_sets[0] = bindings(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT, 2);
		graphics_sets[1] = bindings(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT, 1);
		graphics_sets[2] = bindings(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, 2);
		VK(vkCreatePipelineLayout(device, &(VkPipelineLayoutCreateInfo){TYPE(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = 3, .pSetLayouts = graphics_sets}, NULL, &layout));
		experiment();
		vkDestroyPipelineLayout(device, layout, NULL);
		for (unsigned i = 0; i < 3; ++i)
			vkDestroyDescriptorSetLayout(device, graphics_sets[i], NULL);
		vkDestroyDevice(device, NULL);
	} else
		puts("unsupported=deviceProfile");
	if (mode != MEASURE)
		destroy(instance, messenger, NULL);
	vkDestroyInstance(instance, NULL);
	printf("validationErrors=%u\n", errors);
	if (errors)
		return 1;
	return supported ? 0 : 77;
}
