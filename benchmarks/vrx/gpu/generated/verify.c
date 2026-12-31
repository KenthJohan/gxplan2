/* Generated execution only. No ordinary draw, timed region or queue drain. */
#include "device.h"
#include "state.h"
#include "execution.h"
#include "resources.h"

static const uint32_t bounded[] =
#include "bounded_comp.h"
;
static const uint32_t order_vert[] =
#include "order_vert.h"
;
static const uint32_t order_frag[] =
#include "order_frag.h"
;

// First isolate the two count axes with identical geometry and IDs.
// Then change state and reverse complete groups in the very same slot.
static const Request requests[] = {
{4, {3, 3, 3, 3}, 0, 0},
{4, {3, 3, 3, 3}, 0, 1},
{0, {3, 3, 3, 3}, 0, 0},
{4, {0, 0, 0, 0}, 0, 1},
{5, {3, 3, 3, 3}, 0, 0},
{4, {4, 4, 4, 4}, 0, 1},
{2, {3, 3, 3, 3}, 0, 0},
{4, {0, 1, 2, 4}, 0, 1},
{3, {1, 0, 3, 2}, 0, 1},
{UINT32_MAX, {UINT32_MAX, 1, 0, 3}, 0, 0},
{4, {3, 3, 3, 3}, 0, 2},
{4, {3, 3, 3, 3}, 0, 3},
{4, {3, 3, 3, 3}, 1, 2},
{4, {3, 3, 3, 3}, 1, 3},
};
static FILE                                   *capture;
static VkDescriptorSetLayout                   producer_set;
static VkPipelineLayout                        producer_layout;
static VkPipeline                              producer;
static Buffer                                  vertices, indices, base;
static PFN_vkCmdPreprocessGeneratedCommandsEXT preprocess;
static PFN_vkCmdExecuteGeneratedCommandsEXT    execute;
static PFN_vkCmdBindIndexBuffer2KHR            bind_index;

static void save(Buffer b)
{
	require(fwrite(b.mapped, 1, b.size, capture) == b.size, "Cannot write capture");
}

static void setup(void)
{
	preprocess = (PFN_vkCmdPreprocessGeneratedCommandsEXT)entry("vkCmdPreprocessGeneratedCommandsEXT");
	execute    = (PFN_vkCmdExecuteGeneratedCommandsEXT)entry("vkCmdExecuteGeneratedCommandsEXT");
	bind_index = (PFN_vkCmdBindIndexBuffer2KHR)entry("vkCmdBindIndexBuffer2KHR");
	vkGetDeviceQueue(device, family, 0, &queue);
	VK(vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){TYPE(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = family, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &pool));
	VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 7 * SLOTS}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, SLOTS}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * SLOTS}};
	VK(vkCreateDescriptorPool(device, &(VkDescriptorPoolCreateInfo){TYPE(DESCRIPTOR_POOL_CREATE_INFO), .maxSets = 4 * SLOTS, .poolSizeCount = 3, .pPoolSizes = sizes}, NULL, &descriptors));
	producer_set              = bindings(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 5);
	VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Inputs)};
	VK(vkCreatePipelineLayout(device, &(VkPipelineLayoutCreateInfo){TYPE(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = 1, .pSetLayouts = &producer_set, .pushConstantRangeCount = 1, .pPushConstantRanges = &range}, NULL, &producer_layout));
	producer = kernel(producer_layout, bounded, sizeof bounded);

	vertices = host(2 * MESHES * 24, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
	indices  = host(2 * MESHES * 6, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
	base     = host(16, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
	memcpy(base.mapped, (uint32_t[4]){BASE}, 16);
	float(*vb)[6]    = vertices.mapped;
	uint16_t(*ib)[3] = indices.mapped;
	for (unsigned bank = 0; bank < 2; ++bank) {
		for (unsigned mesh = 0; mesh < MESHES; ++mesh) {
			unsigned slot = bank * MESHES + mesh;
			float    tag  = (2 * mesh + bank) / 32.f;
			memcpy(vb[slot], (float[]){-1, -1 + tag, 3, -1 + tag, -1, 3 + tag}, 24);
			for (unsigned k = 0; k < 3; ++k)
				ib[slot][k] = 3 * mesh + (k + bank) % 3;
		}
	}
	save(base);
	save(vertices);
	save(indices);
}

static void create_slot(Slot *s, VkGeneratedCommandsInfoEXT plan, uint32_t stride, VkMemoryRequirements req)
{
	const uint32_t indirect      = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
	s->request                   = host(sizeof(Request), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	s->counts                    = host(sizeof(Counts), indirect);
	s->tokens                    = host(stride * GROUPS, indirect);
	s->arguments                 = host(sizeof(VkDrawIndexedIndirectCommand) * MESHES, indirect);
	s->records                   = host(4 * (BASE + MESHES * INSTANCES), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	s->pixels                    = host(4 * EXTENT * EXTENT, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
	s->target                    = image(EXTENT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
	s->info                      = plan;
	s->info.indirectAddress      = s->tokens.address;
	s->info.indirectAddressSize  = s->tokens.size;
	s->info.sequenceCountAddress = s->counts.address;
	s->scratch                   = allocate_scratch(&s->info, req);

	VkCommandBuffer cmds[2];
	VK(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){TYPE(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = pool, .commandBufferCount = 2}, cmds));
	s->prepare = cmds[0];
	s->render  = cmds[1];
	VK(vkCreateFence(device, &(VkFenceCreateInfo){TYPE(FENCE_CREATE_INFO)}, NULL, &s->prepared));
	VK(vkCreateFence(device, &(VkFenceCreateInfo){TYPE(FENCE_CREATE_INFO)}, NULL, &s->complete));
	VK(vkAllocateDescriptorSets(device, &(VkDescriptorSetAllocateInfo){TYPE(DESCRIPTOR_SET_ALLOCATE_INFO), .descriptorPool = descriptors, .descriptorSetCount = 1, .pSetLayouts = &producer_set}, &s->producer));
	Buffer io[] = {s->counts, s->tokens, s->arguments, s->records, s->request};
	for (unsigned i = 0; i < sizeof io / sizeof io[0]; ++i)
		bind_buffer(s->producer, i, io[i], VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	sets(graphics_sets, s->graphics);
	bind_buffer(s->graphics[0], 0, s->records, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(s->graphics[1], 0, base, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
}

static void destroy_slot(Slot *s)
{
	require(!s->pending, "Destroying a live slot");
	vkDestroyFence(device, s->complete, NULL);
	vkDestroyFence(device, s->prepared, NULL);
	vkFreeCommandBuffers(device, pool, 2, (VkCommandBuffer[]){s->prepare, s->render});
	release_image(s->target);
	release(s->pixels);
	release(s->scratch);
	release(s->tokens);
	release(s->arguments);
	release(s->counts);
	release(s->request);
	release(s->records);
}

static void start_render(Slot *s, VkPipeline initial)
{
	VkCommandBuffer cmd = s->render;
	transition(cmd, s->target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
	VkRenderingAttachmentInfo color_target = {
	TYPE(RENDERING_ATTACHMENT_INFO), .imageView = s->target.view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue.color.float32 = {0, 0, 1, 1}};
	VkRenderingInfo pass = {TYPE(RENDERING_INFO), .renderArea.extent = {EXTENT, EXTENT}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &color_target};
	vkCmdBeginRendering(cmd, &pass);
	vkCmdSetViewport(cmd, 0, 1, &(VkViewport){0, 0, EXTENT, EXTENT, 0, 1});
	vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, initial);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 2, s->graphics, 0, NULL);
	vkCmdBindVertexBuffers2(cmd, 0, 1, &vertices.handle, &(VkDeviceSize){0}, &(VkDeviceSize){vertices.size / 2}, &(VkDeviceSize){8});
	bind_index(cmd, indices.handle, 0, indices.size / 2, VK_INDEX_TYPE_UINT16);
}

static void dependency(VkCommandBuffer cmd, VkPipelineStageFlags src, VkAccessFlags before, VkPipelineStageFlags dst, VkAccessFlags after)
{
	VkMemoryBarrier barrier = {TYPE(MEMORY_BARRIER), .srcAccessMask = before, .dstAccessMask = after};
	vkCmdPipelineBarrier(cmd, src, dst, 0, 1, &barrier, 0, NULL, 0, NULL);
	printf("barrier src=%#x before=%#x dst=%#x after=%#x\n", src, before, dst, after);
}

static void record(Slot *s, unsigned frame, VkPipeline initial, bool explicit)
{
	VkCommandBuffer          prepare = s->prepare, render = s->render;
	VkCommandBufferBeginInfo begin = {TYPE(COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
	VK(vkBeginCommandBuffer(prepare, &begin));
	// The fence protects host retirement. Reuse also orders device reads
	// and writes against the next producer, scratch writer and image copy.
	if (frame >= SLOTS) {
		VkPipelineStageFlags writers = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT | VK_PIPELINE_STAGE_TRANSFER_BIT;
		VkAccessFlags        writes  = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COMMAND_PREPROCESS_WRITE_BIT_EXT | VK_ACCESS_TRANSFER_WRITE_BIT;
		dependency(prepare, writers | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, writes, writers, writes);
	}
	vkCmdBindPipeline(prepare, VK_PIPELINE_BIND_POINT_COMPUTE, producer);
	vkCmdBindDescriptorSets(prepare, VK_PIPELINE_BIND_POINT_COMPUTE, producer_layout, 0, 1, &s->producer, 0, NULL);
	Inputs inputs = {s->arguments.address, vertices.address, indices.address, s->info.indirectExecutionSet != VK_NULL_HANDLE};
	vkCmdPushConstants(prepare, producer_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof inputs, &inputs);
	vkCmdDispatch(prepare, 1, 1, 1);
	dependency(prepare, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
	VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
	VK_ACCESS_COMMAND_PREPROCESS_READ_BIT_EXT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT);

	// Snapshot exactly the recording state at the point of execution.
	VK(vkBeginCommandBuffer(render, &begin));
	start_render(s, initial);
	if (explicit) {
		preprocess(prepare, &s->info, render);
		dependency(prepare, VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT, VK_ACCESS_COMMAND_PREPROCESS_WRITE_BIT_EXT,
		VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
	}
	VK(vkEndCommandBuffer(prepare));
	execute(render, explicit, &s->info);
	vkCmdEndRendering(render);
	transition(render, s->target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
	VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
	VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {EXTENT, EXTENT, 1}};
	vkCmdCopyImageToBuffer(render, s->target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->pixels.handle, 1, &copy);
	dependency(render, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
	VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
	VK(vkEndCommandBuffer(render));
}

static void enqueue(Slot *s, unsigned frame, VkPipeline initial, bool explicit)
{
	require(!s->pending, "Reusing pending scratch");
	memcpy(s->request.mapped, &requests[frame], sizeof(Request));
	printf("submit serial=%u slot=%u address=%" PRIu64 " split=%u\n",
	frame + 1, frame % SLOTS, s->info.preprocessAddress, frame < SLOTS);
	record(s, frame, initial, explicit);
	VkCommandBuffer cmds[] = {s->prepare, s->render};
	VkSubmitInfo    info   = {TYPE(SUBMIT_INFO), .commandBufferCount = frame < SLOTS ? 1 : 2, .pCommandBuffers = cmds};
	VK(vkQueueSubmit(queue, 1, &info, frame < SLOTS ? s->prepared : s->complete));
	s->pending = frame + 1;
}

static void check_pending(const Slot *s)
{
	require(vkGetFenceStatus(device, s->complete) == VK_NOT_READY, "Execution passed a closed gate");
}

static void hold_executions(Slot slots[SLOTS], VkSemaphore gate)
{
	// Both slots have work on the queue before the first host wait.
	for (unsigned i = 0; i < SLOTS; ++i) {
		Slot                         *s      = &slots[i];
		uint64_t                      serial = s->pending;
		VkTimelineSemaphoreSubmitInfo wait   = {TYPE(TIMELINE_SEMAPHORE_SUBMIT_INFO), .waitSemaphoreValueCount = 1, .pWaitSemaphoreValues = &serial};
		VkSubmitInfo                  info   = {TYPE(SUBMIT_INFO), .pNext = &wait, .waitSemaphoreCount = 1, .pWaitSemaphores = &gate, .pWaitDstStageMask = &(VkPipelineStageFlags){VK_PIPELINE_STAGE_ALL_COMMANDS_BIT}, .commandBufferCount = 1, .pCommandBuffers = &s->render};
		VK(vkQueueSubmit(queue, 1, &info, s->complete));
	}
	for (unsigned i = 0; i < SLOTS; ++i) {
		VK(vkWaitForFences(device, 1, &slots[i].prepared, VK_TRUE, UINT64_MAX));
		check_pending(&slots[i]);
		printf("prepared serial=%u pending=%u\n", slots[i].pending, slots[i].pending);
	}
}

static void retire(Slot *s, Slot *other, VkSemaphore gate)
{
	unsigned serial = s->pending, peer = other->pending;
	require(serial && (!peer || serial + 1 == peer), "Out of order retirement");
	if (serial <= SLOTS) {
		check_pending(s);
		VK(vkSignalSemaphore(device, &(VkSemaphoreSignalInfo){TYPE(SEMAPHORE_SIGNAL_INFO), .semaphore = gate, .value = serial}));
	}
	VK(vkWaitForFences(device, 1, &s->complete, VK_TRUE, UINT64_MAX));
	VK(vkGetFenceStatus(device, s->complete));
	if (serial == 1)
		check_pending(other);
	printf("retire serial=%u peer=%u address=%" PRIu64 "\n", serial, peer, s->info.preprocessAddress);
	save(s->request);
	save(s->counts);
	save(s->tokens);
	save(s->arguments);
	save(s->records);
	save(s->pixels);
	VK(vkResetFences(device, 1, &s->complete));
	s->pending = 0;
}

static void series(Graphics g, bool explicit)
{
	uint32_t                              stride;
	VkIndirectCommandsLayoutUsageFlagsEXT flags    = explicit ? VK_INDIRECT_COMMANDS_LAYOUT_USAGE_EXPLICIT_PREPROCESS_BIT_EXT : 0;
	VkIndirectCommandsLayoutEXT           commands = command_layout(g.set != VK_NULL_HANDLE, VK_INDIRECT_COMMANDS_INPUT_MODE_VULKAN_INDEX_BUFFER_EXT, true, GROUPS, DRAWS, &stride, flags, false);
	require(commands != VK_NULL_HANDLE, "Unsupported sequence layout");
	VkGeneratedCommandsPipelineInfoEXT fixed = {TYPE(GENERATED_COMMANDS_PIPELINE_INFO_EXT), .pipeline = g.handles[0]};
	VkGeneratedCommandsInfoEXT         plan  = {TYPE(GENERATED_COMMANDS_INFO_EXT), .pNext = g.set ? NULL : &fixed, .shaderStages = GRAPHICS,
	         .indirectExecutionSet = g.set, .indirectCommandsLayout = commands, .maxSequenceCount = GROUPS, .maxDrawCount = DRAWS};
	VkMemoryRequirements               req   = scratch_requirements(&plan);
	printf("plan select=%u explicit=%u groups=%u draws=%u stride=%u scratch=%" PRIu64 " alignment=%" PRIu64 " types=%#x vb=%" PRIu64 " ib=%" PRIu64 "\n",
	g.set != VK_NULL_HANDLE, explicit, plan.maxSequenceCount, plan.maxDrawCount, stride, req.size, req.alignment, req.memoryTypeBits, vertices.address, indices.address);

	VkSemaphore               gate;
	VkSemaphoreTypeCreateInfo timeline = {TYPE(SEMAPHORE_TYPE_CREATE_INFO), .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE};
	VK(vkCreateSemaphore(device, &(VkSemaphoreCreateInfo){TYPE(SEMAPHORE_CREATE_INFO), .pNext = &timeline}, NULL, &gate));
	Slot slots[SLOTS] = {0};
	for (unsigned i = 0; i < SLOTS; ++i) {
		Slot *s = &slots[i];
		create_slot(s, plan, stride, req);
		printf("slot id=%u buffer=%" PRIu64 " size=%" PRIu64 " type=%u address=%" PRIu64 " bytes=%" PRIu64 " counter=%" PRIu64 " stream=%" PRIu64 " span=%" PRIu64 " args=%" PRIu64 " records=%" PRIu64 "\n",
		i, s->scratch.address, s->scratch.size, s->scratch.memory_type, s->info.preprocessAddress, s->info.preprocessSize, s->info.sequenceCountAddress, s->info.indirectAddress, s->info.indirectAddressSize, s->arguments.address, s->records.address);
	}
	VkDeviceAddress a = slots[0].info.preprocessAddress, b = slots[1].info.preprocessAddress;
	require((a > b ? a - b : b - a) >= req.size, "Overlapping scratch");
	unsigned frames = sizeof requests / sizeof requests[0];
	for (unsigned i = 0; i < frames + SLOTS; ++i) {
		Slot *s = &slots[i % SLOTS];
		if (i >= SLOTS)
			retire(s, &slots[(i + 1) % SLOTS], gate);
		if (i < frames)
			enqueue(s, i, g.handles[0], explicit);
		if (i + 1 == SLOTS)
			hold_executions(slots, gate);
	}
	for (unsigned i = 0; i < SLOTS; ++i)
		destroy_slot(&slots[i]);
	VK(vkResetDescriptorPool(device, descriptors, 0));
	vkDestroySemaphore(device, gate, NULL);
	destroy_layout(device, commands, NULL);
}

// Query a real maximum layout without allocating its multi-GiB stream
// or scratch. Use the same checked byte calculation as the live slots.
static void check_wide_scratch(Graphics g)
{
	uint32_t                    stride;
	uint32_t                    count    = limits.maxIndirectSequenceCount;
	VkIndirectCommandsLayoutEXT commands = command_layout(true, VK_INDIRECT_COMMANDS_INPUT_MODE_VULKAN_INDEX_BUFFER_EXT, false, count, 0, &stride, 0, false);
	require(commands != VK_NULL_HANDLE, "Unsupported maximum layout");
	VkGeneratedCommandsInfoEXT plan = {TYPE(GENERATED_COMMANDS_INFO_EXT), .shaderStages = GRAPHICS, .indirectExecutionSet = g.set, .indirectCommandsLayout = commands, .maxSequenceCount = count};
	VkMemoryRequirements       req  = scratch_requirements(&plan);
	VkDeviceSize               bytes;
	require(scratch_bytes(req.size, req.alignment, &bytes), "Invalid maximum scratch requirement");
	printf("maximum sequences=%u stride=%u scratch=%" PRIu64 " alignment=%" PRIu64 " padded=%" PRIu64 "\n", count, stride, req.size, req.alignment, bytes);
	destroy_layout(device, commands, NULL);
}

static void experiment(void)
{
	require(first_instance && multi_draw && limits.deviceGeneratedCommandsMultiDrawIndirectCount, "Missing counted draw features");
	require(count_capacity(4095, 4097) && !count_capacity(4096, 4096) && !count_capacity(65536, 65536) &&
	        !count_capacity(0, 1) && !count_capacity(1, 0) && !count_capacity(limits.maxIndirectSequenceCount + 1, 1),
	"Count boundary failure");
	VkDeviceSize bytes;
	require(scratch_bytes(UINT32_MAX, 256, &bytes) && bytes == (uint64_t)UINT32_MAX + 255 && !scratch_bytes(UINT64_MAX, 256, &bytes), "Scratch width failure");
	printf("lastProduct=%u rejectedProduct=%u rejectedWrap=1\n", 4095 * 4097, 4096 * 4096);
	setup();
	bool selection = (limits.supportedIndirectCommandsShaderStagesPipelineBinding & GRAPHICS) == GRAPHICS && limits.maxIndirectPipelineCount >= 2;
	for (uint32_t select = 0; select <= (unsigned)selection; ++select) {
		Graphics g = {0};
		for (uint32_t bank = 0; bank <= select; ++bank) {
			VkSpecializationMapEntry entry = {0, 0, sizeof bank};
			VkSpecializationInfo     id    = {1, &entry, sizeof bank, &bank};
			g.handles[bank]                = pipeline(select, (Shaders){order_vert, order_frag, sizeof order_vert, sizeof order_frag, &id});
		}
		if (select) {
			g.set = pipeline_set(g.handles[0], g.handles[1], 2);
			check_wide_scratch(g);
		}
		series(g, false);
		series(g, true);
		if (select)
			destroy_set(device, g.set, NULL);
		for (uint32_t bank = 0; bank <= select; ++bank)
			vkDestroyPipeline(device, g.handles[bank], NULL);
	}
	release(base);
	release(vertices);
	release(indices);
	vkDestroyPipeline(device, producer, NULL);
	vkDestroyPipelineLayout(device, producer_layout, NULL);
	vkDestroyDescriptorSetLayout(device, producer_set, NULL);
	vkDestroyDescriptorPool(device, descriptors, NULL);
	vkDestroyCommandPool(device, pool, NULL);
}

int main(int argc, char **argv)
{
	require(argc == 2, "Usage: verify <fresh readback file>");
	capture = fopen(argv[1], "wbx");
	require(capture != NULL, "Cannot open readback file");
	setvbuf(stdout, NULL, _IOLBF, 0);
	int result = run(experiment, CHECK_EXECUTION);
	require(fclose(capture) == 0, "Cannot close readback file");
	return result;
}
