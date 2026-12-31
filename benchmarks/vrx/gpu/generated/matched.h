/* Resident scene, common producers and ordered consumers for 10.2 and 10.4. */
#include "device.h"
#include "state.h"
#include "resources.h"

static const uint32_t classify[] =
#include "classify.h"
;
static const uint32_t scatter[] =
#include "scatter.h"
;
static const uint32_t groups[] =
#include "groups.h"
;
static const uint32_t sequences[] =
#include "sequences.h"
;
static const uint32_t selection_vert[] =
#include "selection_vert.h"
;
static const uint32_t selection_frag[] =
#include "selection_frag.h"
;

static FILE                                *capture;
static VkPipelineLayout                     compute_layout;
static VkDescriptorSetLayout                compute_sets[3];
static VkPipeline                           compute[4];
static VkSampler                            sampler;
static Image                                red;
static PFN_vkCmdBindIndexBuffer2KHR         bind_index;
static PFN_vkCmdExecuteGeneratedCommandsEXT execute;

static VkCommandBuffer cmd;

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

static void setup(uint32_t slots)
{
	bind_index = (PFN_vkCmdBindIndexBuffer2KHR)entry("vkCmdBindIndexBuffer2KHR");
	execute    = (PFN_vkCmdExecuteGeneratedCommandsEXT)entry("vkCmdExecuteGeneratedCommandsEXT");
	vkGetDeviceQueue(device, family, 0, &queue);
	VK(vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){TYPE(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = family, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &pool));
	VK(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){TYPE(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = pool, .commandBufferCount = 1}, &cmd));

	VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 22 * slots}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 5 * slots}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * slots}};
	VK(vkCreateDescriptorPool(device, &(VkDescriptorPoolCreateInfo){TYPE(DESCRIPTOR_POOL_CREATE_INFO), .maxSets = 15 * slots, .poolSizeCount = 3, .pPoolSizes = sizes}, NULL, &descriptors));
	compute_sets[0]                  = bindings(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 2);
	compute_sets[1]                  = bindings(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 3);
	compute_sets[2]                  = bindings(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 1);
	VkPushConstantRange        range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Parameters)};
	VkPipelineLayoutCreateInfo info  = {TYPE(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = 3, .pSetLayouts = compute_sets, .pushConstantRangeCount = 1, .pPushConstantRanges = &range};
	VK(vkCreatePipelineLayout(device, &info, NULL, &compute_layout));
	compute[0] = kernel(compute_layout, classify, sizeof classify);
	compute[1] = kernel(compute_layout, scatter, sizeof scatter);
	compute[2] = kernel(compute_layout, groups, sizeof groups);
	compute[3] = kernel(compute_layout, sequences, sizeof sequences);

	red = image(1, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
	VK(vkCreateSampler(device, &(VkSamplerCreateInfo){TYPE(SAMPLER_CREATE_INFO)}, NULL, &sampler));
	begin();
	transition(cmd, red, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
	vkCmdClearColorImage(cmd, red.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &(VkClearColorValue){.float32 = {1, 0, 0, 1}}, 1, &color);
	transition(cmd, red, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
	finish();
}

static void teardown(void)
{
	vkDestroySampler(device, sampler, NULL);
	release_image(red);
	for (unsigned i = 0; i < 4; ++i)
		vkDestroyPipeline(device, compute[i], NULL);
	for (unsigned i = 0; i < 3; ++i) {
		vkDestroyDescriptorSetLayout(device, compute_sets[i], NULL);
	}
	vkDestroyPipelineLayout(device, compute_layout, NULL);
	vkDestroyDescriptorPool(device, descriptors, NULL);
	vkDestroyCommandPool(device, pool, NULL);
}

static void populate(Scene s, View v)
{
	// Reproduce scenes 3, 5 and 7 from driven/visibility.c at step 3.
	float(*objects)[16] = v.objects.mapped;
	for (unsigned i = 0; i < CANDIDATES; ++i) {
		unsigned x = s.scene == 3 ? (i % 8) * 1250 + i / 8 : i;
		memcpy(objects[i], (float[16]){[0] = 1.f / SIDE, [1] = 1.f / SIDE, [4] = i, [8] = x, [9] = i % 29, [10] = i % 13, [11] = .25f, [12] = (2 * (i % SIDE) + 1.f) / SIDE - 1, [13] = (2 * (i / SIDE) + 1.f) / SIDE - .5f}, 64);
	}
	float first = s.view ? CANDIDATES - 1248 - 24 : 24;
	memcpy(v.camera.mapped, (float[][4]){{1, 0, 0, -first - .25f}, {-1, 0, 0, first + 1248 - .75f}, {0, 1, 0, 0}, {0, -1, 0, 29}, {0, 0, 1, 0}, {0, 0, -1, 13}, {s.view ? 1000000 : 1, s.width, s.meshes, s.counted}}, 112);

	// Both banks have identical packing, fetch widths, mesh IDs and
	// pixel coverage. The subpixel shift and cyclic permutation are
	// independent witnesses in the diagnostic shader.
	float(*vertices)[6]   = v.vertices.mapped;
	uint16_t(*indices)[3] = v.indices.mapped;
	for (unsigned bank = 0; bank < 2; ++bank) {
		float dy = bank * .125f;
		for (unsigned j = 0; j < s.meshes; ++j) {
			unsigned slot = bank * s.meshes + j;
			memcpy(vertices[slot], (float[]){-1, -1 + dy, 2 + (float)j / 100000, -1 + dy, -1, 2 + dy}, 24);
			for (unsigned k = 0; k < 3; ++k)
				indices[slot][k] = 3 * j + (k + bank) % 3;
		}
	}
	memcpy(v.ranges[0].mapped, (uint32_t[8]){0, 0, 0, 0, CANDIDATES * 16, 28, v.mask.size / 4, 0}, 32);
	memcpy(v.ranges[1].mapped, (uint32_t[8]){0, 0, 0, BASE * 4, v.mask.size / 4, v.raw.size / 4, 2, CANDIDATES * 4}, 32);
	*(uint32_t *)v.base.mapped = BASE;
}

static View open_view(Scene s, bool partition)
{
	const uint32_t storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, indirect = storage | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
	View           v = {
	          .objects  = host(64 * CANDIDATES, storage),
	          .camera   = host(112, storage),
	          .mask     = host(4 * (4 + 2 * BLOCKS + 4 * CANDIDATES), storage),
	          .raw      = host(8 + 20 * s.capacity, indirect),
	          .flags    = host(8, storage),
	          .records  = host(16 * (BASE + CANDIDATES), storage),
	          .ranges   = {host(32, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT), host(32, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)},
	          .base     = host(16, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT),
	          .vertices = host(48 * s.meshes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
	          .indices  = host(12 * s.meshes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT),
	          .grouped  = partition ? host(20 * s.capacity, indirect) : (Buffer){0},
    };
	populate(s, v);
	for (unsigned i = 0; i < 4; ++i) {
		sets(compute_sets, v.compute[i]);
		if (i < 2)
			bind_buffer(v.compute[i][2], 0, v.ranges[i], VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
	}
	bind_buffer(v.compute[0][0], 0, v.objects, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[0][0], 1, v.camera, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[0][1], 0, v.mask, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[1][0], 0, v.mask, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[1][1], 0, v.raw, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[1][1], 1, v.flags, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[1][1], 2, v.records, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[2][0], 0, v.mask, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[2][0], 1, v.raw, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	if (partition)
		bind_buffer(v.compute[2][1], 0, v.grouped, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	sets(graphics_sets, v.graphics);
	bind_buffer(v.graphics[0], 0, v.objects, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.graphics[0], 1, v.records, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.graphics[1], 0, v.base, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
	VkDescriptorImageInfo texture = {sampler, red.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	for (unsigned i = 0; i < 2; ++i) {
		VkWriteDescriptorSet write = {TYPE(WRITE_DESCRIPTOR_SET), .dstSet = v.graphics[2], .dstBinding = i, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &texture};
		vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
	}
	return v;
}

static void close_view(View v)
{
	Buffer buffers[] = {v.objects, v.camera, v.mask, v.raw, v.flags, v.records, v.ranges[0], v.ranges[1], v.base, v.vertices, v.indices, v.grouped};
	for (size_t i = 0; i < sizeof buffers / sizeof buffers[0]; ++i)
		release(buffers[i]);
}

static Graphics graphics(bool select, bool diagnostic)
{
	Graphics g = {0};
	for (uint32_t bank = 0; bank <= (uint32_t)select; ++bank) {
		VkSpecializationMapEntry entry    = {0, 0, sizeof bank};
		VkSpecializationInfo     id       = {1, &entry, sizeof bank, &bank};
		Shaders                  observed = {selection_vert, selection_frag, sizeof selection_vert, sizeof selection_frag, &id};
		g.handles[bank]                   = pipeline(select, diagnostic ? observed : ordinary);
	}
	if (select)
		g.set = pipeline_set(g.handles[0], g.handles[1], 2);
	return g;
}

static Plan plan(Scene s, uint32_t state, bool explicit)
{
	// An interval ends at the first change of either enabled binding.
	uint32_t n = state & PIPELINE ? 256 : (state & GEOMETRY ? 512 : CANDIDATES);
	Plan     p = {.state = state, .group_size = n, .groups = (CANDIDATES + n - 1) / n, .max_draws = n / s.width};
	require(p.max_draws <= max_draws, "Ordinary indirect call exceeds maxDrawIndirectCount");
	p.commands = command_layout(state & PIPELINE, state & GEOMETRY ? VK_INDIRECT_COMMANDS_INPUT_MODE_VULKAN_INDEX_BUFFER_EXT : 0,
	true, p.groups, p.max_draws, &p.stride, explicit ? VK_INDIRECT_COMMANDS_LAYOUT_USAGE_EXPLICIT_PREPROCESS_BIT_EXT : 0, false);
	require(p.commands != VK_NULL_HANDLE, "Unsupported generated sequence");
	return p;
}

static void produce(VkCommandBuffer cmd, View v, Plan p, const Parameters *params, bool segmented)
{
	unsigned last = params ? 3 : segmented ? 2 :
	                                         1;
	for (uint32_t i = 0; i <= last; ++i) {
		uint32_t dispatch = BLOCKS;
		if (i == 2) {
			if (!segmented)
				continue;
			uint32_t partition[] = {CANDIDATES, p.group_size};
			vkCmdPushConstants(cmd, compute_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof partition, partition);
			dispatch = p.groups;
		}
		if (i == 3) {
			vkCmdPushConstants(cmd, compute_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof *params, params);
			dispatch = (p.groups + BLOCK - 1) / BLOCK;
		}
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compute[i]);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compute_layout, 0, 3, v.compute[i], 0, NULL);
		vkCmdDispatch(cmd, dispatch, 1, 1);
		VkMemoryBarrier      barrier = {TYPE(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
		VkPipelineStageFlags stages  = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		if (i == last) {
			stages = VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
			barrier.dstAccessMask |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
			if (params) {
				stages |= VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT;
				barrier.dstAccessMask |= VK_ACCESS_COMMAND_PREPROCESS_READ_BIT_EXT;
			}
		}
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, stages, 0, 1, &barrier, 0, NULL, 0, NULL);
	}
}

static void geometry(VkCommandBuffer cmd, View v, unsigned bank)
{
	VkDeviceSize size = v.vertices.size / 2, offset = bank * size, stride = 8;
	vkCmdBindVertexBuffers2(cmd, 0, 1, &v.vertices.handle, &offset, &size, &stride);
	size = v.indices.size / 2;
	bind_index(cmd, v.indices.handle, bank * size, size, VK_INDEX_TYPE_UINT16);
}

static void partition(Scene s, Plan p, Group *list)
{
	for (unsigned i = 0; i < p.groups; ++i) {
		uint32_t first = i * p.group_size;
		uint32_t slot = first / s.width, left = s.capacity - slot;
		list[i] = (Group){slot, left < p.max_draws ? left : p.max_draws,
		(p.state & PIPELINE) ? (first / 256) % 2 : 0,
		(p.state & GEOMETRY) ? (first / 512) % 2 : 0};
	}
}

static void grouped(VkCommandBuffer cmd, Scene s, View v, Plan p, Graphics g, Buffer counts, Buffer args, VkDeviceSize offset, const Group *list, Call *trace)
{
	// No host visibility list. Only rebind the state that changes.
	unsigned previous_pipeline = 0, previous_geometry = 0;
	for (unsigned i = 0; i < p.groups; ++i) {
		unsigned pipeline = list[i].pipeline, bank = list[i].bank;
		if (pipeline != previous_pipeline)
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.handles[pipeline]);
		if (bank != previous_geometry)
			geometry(cmd, v, bank);
		previous_pipeline = pipeline;
		previous_geometry = bank;
		uint32_t     slot = list[i].slot, count = list[i].capacity;
		VkDeviceSize start        = offset + slot * 20;
		VkDeviceSize count_offset = 4 * i;
		if (s.counted)
			vkCmdDrawIndexedIndirectCount(cmd, args.handle, start, counts.handle, count_offset, count, 20);
		else
			vkCmdDrawIndexedIndirect(cmd, args.handle, start, count, 20);
		if (trace)
			trace[i] = (Call){
			.arguments = args.address + start,
			.count     = s.counted ? counts.address + count_offset : 0,
			.vertices  = v.vertices.address + bank * (v.vertices.size / 2),
			.indices   = v.indices.address + bank * (v.indices.size / 2),
			.pipeline  = pipeline,
			.capacity  = count,
			};
	}
}

static void start_pass(VkCommandBuffer cmd, Image target, View v, Graphics g, bool copied)
{
	transition(cmd, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	copied ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, copied ? VK_ACCESS_TRANSFER_READ_BIT : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
	VkRenderingAttachmentInfo attachment = {
	TYPE(RENDERING_ATTACHMENT_INFO), .imageView = target.view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue.color.float32 = {0, 0, 1, 1}};
	VkRenderingInfo pass = {TYPE(RENDERING_INFO), .renderArea.extent = {SIDE, SIDE}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &attachment};
	vkCmdBeginRendering(cmd, &pass);
	vkCmdSetViewport(cmd, 0, 1, &(VkViewport){0, SIDE, SIDE, -SIDE, 0, 1});
	vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.handles[0]);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 3, v.graphics, 0, NULL);
	geometry(cmd, v, 0);
}

static void end_pass(VkCommandBuffer cmd, Image target, Buffer dst)
{
	vkCmdEndRendering(cmd);
	transition(cmd, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
	VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
	VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {SIDE, SIDE, 1}};
	vkCmdCopyImageToBuffer(cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.handle, 1, &copy);
}

static void save(Buffer b, VkDeviceSize offset, VkDeviceSize size)
{
	require(offset <= b.size && size <= b.size - offset, "Readback range exceeds allocation");
	require(fwrite((char *)b.mapped + offset, 1, size, capture) == size, "Cannot write capture");
}

static Parameters parameters(Scene s, View v, Plan p, VkDeviceAddress arguments, uint32_t swap)
{
	// In the high frustum, exchange two live groups across candidate
	// 9216. In the low frustum, use the first boundary of the field.
	uint32_t boundary = s.view ? 9216 : (swap == SWAP_PIPELINE ? 256 : 512);
	return (Parameters){
	.arguments    = arguments,
	.vertices     = v.vertices.address,
	.indices      = v.indices.address,
	.state        = p.state,
	.candidates   = CANDIDATES,
	.group_size   = p.group_size,
	.width        = s.width,
	.meshes       = s.meshes,
	.counted      = s.counted,
	.stride_words = p.stride / 4,
	.swap         = swap,
	.left         = swap ? boundary / p.group_size - 1 : 0,
	};
}

static const Scene workloads[] = {
{.scene = 3, .width = 8, .meshes = 125},
{.scene = 5, .width = 8, .meshes = 125},
{.scene = 7, .width = 1, .meshes = CANDIDATES},
{.scene = 7, .width = 1, .meshes = CANDIDATES, .counted = true},
};
