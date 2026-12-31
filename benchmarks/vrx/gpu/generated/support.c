/* Direct Vulkan object and limit checks only. No command recording. */
#include "device.h"

static void probe_layout(VkPipeline fixed, VkIndirectExecutionSetEXT set, VkIndirectCommandsInputModeFlagBitsEXT mode, bool counted)
{
	printf("path=%s mode=%u action=%s ", set ? "select" : "fixed", mode, counted ? "count" : "indexed");
	/* Offsets are increasing. Only a COUNT token consumes maxDrawCount. */
	uint32_t                    sequences = counted ? 1 : limits.maxIndirectSequenceCount;
	uint32_t                    draws     = counted ? 20000 : 0;
	uint32_t                    stride;
	VkIndirectCommandsLayoutEXT commands = command_layout(set != VK_NULL_HANDLE, mode, counted, sequences, draws, &stride, 0, true);
	if (!commands)
		return;
	VkGeneratedCommandsPipelineInfoEXT           bound = {TYPE(GENERATED_COMMANDS_PIPELINE_INFO_EXT), .pipeline = fixed};
	VkGeneratedCommandsMemoryRequirementsInfoEXT query = {
	TYPE(GENERATED_COMMANDS_MEMORY_REQUIREMENTS_INFO_EXT),
	.pNext                  = set ? NULL : &bound,
	.indirectExecutionSet   = set,
	.indirectCommandsLayout = commands,
	.maxSequenceCount       = sequences,
	.maxDrawCount           = draws};
	VkMemoryRequirements2 result = {TYPE(MEMORY_REQUIREMENTS_2)};
	requirements(device, &query, &result);
	VkMemoryRequirements memory = result.memoryRequirements;
	printf("bytes=%" PRIu64 " alignment=%" PRIu64 " types=%#x\n", memory.size, memory.alignment, memory.memoryTypeBits);
	destroy_layout(device, commands, NULL);
}

static void layouts(VkPipeline fixed, VkIndirectExecutionSetEXT set)
{
	VkIndirectCommandsInputModeFlagBitsEXT modes[] = {0, VK_INDIRECT_COMMANDS_INPUT_MODE_VULKAN_INDEX_BUFFER_EXT, VK_INDIRECT_COMMANDS_INPUT_MODE_DXGI_INDEX_BUFFER_EXT};
	for (unsigned i = 0; i < 3; ++i) {
		probe_layout(fixed, set, modes[i], false);
		probe_layout(fixed, set, modes[i], true);
	}
}

static void probe(void)
{
	VkPipeline fixed = pipeline(false, ordinary);
	layouts(fixed, VK_NULL_HANDLE);
	vkDestroyPipeline(device, fixed, NULL);

	if ((limits.supportedIndirectCommandsShaderStagesPipelineBinding & GRAPHICS) != GRAPHICS)
		puts("path=select unsupported=pipelineBinding");
	else if (limits.maxIndirectPipelineCount < 2)
		puts("path=select unsupported=pipelineCount");
	else {
		VkPipeline                first = pipeline(true, ordinary), second = pipeline(true, ordinary);
		VkIndirectExecutionSetEXT set = pipeline_set(first, second, limits.maxIndirectPipelineCount);
		printf("capacity=%u populated=0,%u\n", limits.maxIndirectPipelineCount, limits.maxIndirectPipelineCount - 1);
		layouts(VK_NULL_HANDLE, set);
		destroy_set(device, set, NULL);
		vkDestroyPipeline(device, second, NULL);
		vkDestroyPipeline(device, first, NULL);
	}
}

int main(void) { return run(probe, CHECK_LAYOUTS); }
