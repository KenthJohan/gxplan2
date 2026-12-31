/* Matched CPU-grouped and device-generated indexed commands. No timers. */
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
static Image                                red, target;
static Buffer                               pixels[2];
static PFN_vkCmdBindIndexBuffer2KHR         bind_index;
static PFN_vkCmdExecuteGeneratedCommandsEXT execute;

static VkPipeline kernel(const uint32_t *code, size_t bytes)
{
	VkShaderModule              shader = module(code, bytes);
	VkComputePipelineCreateInfo info   = {
    TYPE(COMPUTE_PIPELINE_CREATE_INFO), .stage = {TYPE(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = shader, .pName = "main"}, .layout = compute_layout};
	VkPipeline result;
	VK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, NULL, &result));
	vkDestroyShaderModule(device, shader, NULL);
	return result;
}

static void setup(void)
{
	bind_index = (PFN_vkCmdBindIndexBuffer2KHR)entry("vkCmdBindIndexBuffer2KHR");
	execute    = (PFN_vkCmdExecuteGeneratedCommandsEXT)entry("vkCmdExecuteGeneratedCommandsEXT");
	vkGetDeviceQueue(device, family, 0, &queue);
	VK(vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){TYPE(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = family}, NULL, &pool));
	VK(vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){TYPE(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = pool, .commandBufferCount = 1}, &cmd));

	VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 22}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 5}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2}};
	VK(vkCreateDescriptorPool(device, &(VkDescriptorPoolCreateInfo){TYPE(DESCRIPTOR_POOL_CREATE_INFO), .maxSets = 15, .poolSizeCount = 3, .pPoolSizes = sizes}, NULL, &descriptors));
	compute_sets[0]                  = bindings(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 2);
	compute_sets[1]                  = bindings(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 3);
	compute_sets[2]                  = bindings(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 1);
	VkPushConstantRange        range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Parameters)};
	VkPipelineLayoutCreateInfo info  = {TYPE(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = 3, .pSetLayouts = compute_sets, .pushConstantRangeCount = 1, .pPushConstantRanges = &range};
	VK(vkCreatePipelineLayout(device, &info, NULL, &compute_layout));
	compute[0] = kernel(classify, sizeof classify);
	compute[1] = kernel(scatter, sizeof scatter);
	compute[2] = kernel(groups, sizeof groups);
	compute[3] = kernel(sequences, sizeof sequences);

	for (unsigned i = 0; i < 2; ++i)
		pixels[i] = host(4 * SIDE * SIDE, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
	target = image(SIDE, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
	red    = image(1, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
	VK(vkCreateSampler(device, &(VkSamplerCreateInfo){TYPE(SAMPLER_CREATE_INFO)}, NULL, &sampler));
	begin();
	transition(red, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
	vkCmdClearColorImage(cmd, red.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &(VkClearColorValue){.float32 = {1, 0, 0, 1}}, 1, &color);
	transition(red, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
	finish();
}

static void teardown(void)
{
	vkDestroySampler(device, sampler, NULL);
	release_image(red);
	release_image(target);
	for (unsigned i = 0; i < 2; ++i)
		release(pixels[i]);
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

static View open_view(Scene s)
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
	          .grouped  = host(20 * s.capacity, indirect),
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
	VK(vkResetDescriptorPool(device, descriptors, 0));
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

static Plan plan(Scene s, uint32_t state)
{
	// An interval ends at the first change of either enabled binding.
	uint32_t n = state & PIPELINE ? 256 : (state & GEOMETRY ? 512 : CANDIDATES);
	Plan     p = {.state = state, .group_size = n, .groups = (CANDIDATES + n - 1) / n, .max_draws = n / s.width};
	require(p.max_draws <= max_draws, "Ordinary indirect call exceeds maxDrawIndirectCount");
	p.commands = command_layout(state & PIPELINE, state & GEOMETRY ? VK_INDIRECT_COMMANDS_INPUT_MODE_VULKAN_INDEX_BUFFER_EXT : 0,
	true, p.groups, p.max_draws, &p.stride, false);
	require(p.commands != VK_NULL_HANDLE, "Unsupported generated sequence");
	return p;
}

static Buffer preprocessing(VkGeneratedCommandsInfoEXT *info)
{
	VkGeneratedCommandsMemoryRequirementsInfoEXT query = {
	TYPE(GENERATED_COMMANDS_MEMORY_REQUIREMENTS_INFO_EXT),
	.pNext = info->pNext, .indirectExecutionSet = info->indirectExecutionSet, .indirectCommandsLayout = info->indirectCommandsLayout,
	.maxSequenceCount = info->maxSequenceCount, .maxDrawCount = info->maxDrawCount};
	VkMemoryRequirements2 result = {TYPE(MEMORY_REQUIREMENTS_2)};
	requirements(device, &query, &result);
	VkMemoryRequirements r = result.memoryRequirements;
	printf(" scratch=%" PRIu64 " alignment=%" PRIu64 " types=%#x", r.size, r.alignment, r.memoryTypeBits);
	if (!r.size) {
		printf(" address=0 bytes=0");
		return (Buffer){0};
	}
	require(r.alignment && r.size <= UINT64_MAX - (r.alignment - 1), "Invalid preprocessing range");
	Buffer       b          = buffer(r.size + (r.alignment - 1), VK_BUFFER_USAGE_2_PREPROCESS_BUFFER_BIT_EXT, r.memoryTypeBits);
	VkDeviceSize offset     = (r.alignment - b.address % r.alignment) % r.alignment;
	info->preprocessAddress = b.address + offset;
	info->preprocessSize    = r.size;
	printf(" address=%" PRIu64 " bytes=%" PRIu64, info->preprocessAddress, info->preprocessSize);
	return b;
}

static void produce(View v, Plan p, Parameters params, bool segmented)
{
	for (uint32_t i = 0; i < 4; ++i) {
		uint32_t dispatch = BLOCKS;
		if (i == 2) {
			if (!segmented)
				continue;
			uint32_t partition[] = {CANDIDATES, p.group_size};
			vkCmdPushConstants(cmd, compute_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof partition, partition);
			dispatch = p.groups;
		}
		if (i == 3) {
			vkCmdPushConstants(cmd, compute_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof params, &params);
			dispatch = (p.groups + BLOCK - 1) / BLOCK;
		}
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compute[i]);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compute_layout, 0, 3, v.compute[i], 0, NULL);
		vkCmdDispatch(cmd, dispatch, 1, 1);
		VkMemoryBarrier      barrier = {TYPE(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
		VkPipelineStageFlags stages  = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		if (i == 3) {
			stages = VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_COMMAND_PREPROCESS_BIT_EXT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
			barrier.dstAccessMask |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_COMMAND_PREPROCESS_READ_BIT_EXT;
		}
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, stages, 0, 1, &barrier, 0, NULL, 0, NULL);
	}
}

static void geometry(View v, unsigned bank)
{
	VkDeviceSize size = v.vertices.size / 2, offset = bank * size, stride = 8;
	vkCmdBindVertexBuffers2(cmd, 0, 1, &v.vertices.handle, &offset, &size, &stride);
	size = v.indices.size / 2;
	bind_index(cmd, v.indices.handle, bank * size, size, VK_INDEX_TYPE_UINT16);
}

static void grouped(Scene s, View v, Plan p, Graphics g, Buffer counts, Buffer args, VkDeviceSize offset)
{
	// No host visibility list. Only rebind the state that changes.
	unsigned previous_pipeline = 0, previous_geometry = 0;
	for (unsigned i = 0; i < p.groups; ++i) {
		unsigned first    = i * p.group_size;
		unsigned pipeline = (p.state & PIPELINE) ? (first / 256) % 2 : 0;
		unsigned bank     = (p.state & GEOMETRY) ? (first / 512) % 2 : 0;
		if (pipeline != previous_pipeline)
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.handles[pipeline]);
		if (bank != previous_geometry)
			geometry(v, bank);
		previous_pipeline = pipeline;
		previous_geometry = bank;
		uint32_t     slot = first / s.width, left = s.capacity - slot;
		uint32_t     count        = left < p.max_draws ? left : p.max_draws;
		VkDeviceSize start        = offset + slot * 20;
		VkDeviceSize count_offset = 4 * i;
		if (s.counted)
			vkCmdDrawIndexedIndirectCount(cmd, args.handle, start, counts.handle, count_offset, count, 20);
		else
			vkCmdDrawIndexedIndirect(cmd, args.handle, start, count, 20);
		Call call = {
		.arguments = args.address + start,
		.count     = s.counted ? counts.address + count_offset : 0,
		.vertices  = v.vertices.address + bank * (v.vertices.size / 2),
		.indices   = v.indices.address + bank * (v.indices.size / 2),
		.pipeline  = pipeline,
		.capacity  = count,
		};
		require(fwrite(&call, sizeof call, 1, capture) == 1, "Cannot write CPU call");
	}
}

static void start_pass(View v, Graphics g)
{
	transition(target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
	VkRenderingAttachmentInfo attachment = {
	TYPE(RENDERING_ATTACHMENT_INFO), .imageView = target.view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue.color.float32 = {0, 0, 1, 1}};
	VkRenderingInfo pass = {TYPE(RENDERING_INFO), .renderArea.extent = {SIDE, SIDE}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &attachment};
	vkCmdBeginRendering(cmd, &pass);
	vkCmdSetViewport(cmd, 0, 1, &(VkViewport){0, SIDE, SIDE, -SIDE, 0, 1});
	vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.handles[0]);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 3, v.graphics, 0, NULL);
	geometry(v, 0);
}

static void end_pass(Buffer dst)
{
	vkCmdEndRendering(cmd);
	transition(target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
	VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
	VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {SIDE, SIDE, 1}};
	vkCmdCopyImageToBuffer(cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.handle, 1, &copy);
}

static void save(Buffer b, VkDeviceSize offset, VkDeviceSize size)
{
	require(offset <= b.size && size <= b.size - offset, "Readback range exceeds allocation");
	require(fwrite((char *)b.mapped + offset, 1, size, capture) == size, "Cannot write capture");
}

static void pair(Scene s, View v, Plan p, Graphics g, bool diagnostic, uint32_t swap)
{
	bool         segmented = s.counted && p.groups > 1;
	Buffer       args      = segmented ? v.grouped : v.raw;
	VkDeviceSize offset    = segmented ? 0 : 8;
	Buffer       stream    = host(p.stride * p.groups, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
	Buffer       counts    = segmented ? host(4 * p.groups, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT) : v.raw;
	if (segmented)
		bind_buffer(v.compute[2][1], 1, counts, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[3][0], 0, counts, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	bind_buffer(v.compute[3][1], 0, stream, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
	// In the high frustum, exchange two live groups across candidate
	// 9216. In the low frustum, use the first boundary of the field.
	uint32_t   boundary = s.view ? 9216 : (swap == SWAP_PIPELINE ? 256 : 512);
	Parameters params   = {
	  .arguments    = args.address + offset,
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
	VkGeneratedCommandsPipelineInfoEXT fixed = {TYPE(GENERATED_COMMANDS_PIPELINE_INFO_EXT), .pipeline = g.handles[0]};
	VkGeneratedCommandsInfoEXT         info  = {
    TYPE(GENERATED_COMMANDS_INFO_EXT), .pNext = g.set ? NULL : &fixed, .shaderStages = GRAPHICS,
	         .indirectExecutionSet = g.set, .indirectCommandsLayout = p.commands, .indirectAddress = stream.address, .indirectAddressSize = stream.size,
	         .maxSequenceCount = p.groups, .maxDrawCount = p.max_draws};
	printf("scene=%u view=%u counted=%u state=%u diagnostic=%u swap=%u groups=%u draws=%u stride=%u args=%" PRIu64 " vb=%" PRIu64 " ib=%" PRIu64,
	s.scene, s.view, s.counted, p.state, diagnostic, swap, p.groups, p.max_draws, p.stride, params.arguments, params.vertices, params.indices);
	printf(" counter=%" PRIu64, s.counted ? counts.address : 0);
	Buffer scratch = preprocessing(&info);
	begin();
	produce(v, p, params, segmented);
	start_pass(v, g);
	grouped(s, v, p, g, counts, args, offset);
	end_pass(pixels[0]);
	start_pass(v, g);
	execute(cmd, VK_FALSE, &info);
	end_pass(pixels[1]);
	VkMemoryBarrier host_read = {TYPE(MEMORY_BARRIER), .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host_read, 0, NULL, 0, NULL);
	finish();

	uint32_t *totals  = v.raw.mapped;
	unsigned  changed = 0;
	for (unsigned i = 0; i < SIDE * SIDE; ++i)
		changed += ((uint32_t *)pixels[0].mapped)[i] != ((uint32_t *)pixels[1].mapped)[i];
	printf(" commands=%u records=%u changed=%u\n", totals[0], totals[1], changed);
	save(v.mask, 0, v.mask.size);
	save(v.raw, 0, v.raw.size);
	save(v.flags, 0, v.flags.size);
	save(v.records, BASE * 16, (VkDeviceSize)totals[1] * 16);
	if (segmented) {
		save(counts, 0, counts.size);
		save(args, 0, args.size);
		release(counts);
	}
	save(stream, 0, stream.size);
	for (unsigned i = 0; i < 2; ++i)
		save(pixels[i], 0, pixels[i].size);
	require((changed != 0) == (swap != 0), "Unexpected image comparison");
	release(scratch);
	release(stream);
}

static void experiment(void)
{
	static const Scene workloads[] = {
	{.scene = 3, .width = 8, .meshes = 125},
	{.scene = 5, .width = 8, .meshes = 125},
	{.scene = 7, .width = 1, .meshes = CANDIDATES},
	{.scene = 7, .width = 1, .meshes = CANDIDATES, .counted = true},
	};
	require(multi_draw && first_instance && indirect_count && limits.deviceGeneratedCommandsMultiDrawIndirectCount, "Missing matched indirect controls");
	bool selection = (limits.supportedIndirectCommandsShaderStagesPipelineBinding & GRAPHICS) == GRAPHICS && limits.maxIndirectPipelineCount >= 2;
	printf("graphicsSet=%u uniformBase=%d dynamicStride=8\n", selection, BASE);
	setup();
	for (unsigned diagnostic = 0; diagnostic < 2; ++diagnostic) {
		for (unsigned state = 0; state < 4; ++state) {
			if ((state & PIPELINE) && !selection)
				continue;
			Graphics g = graphics(state & PIPELINE, diagnostic);
			for (size_t i = 0; i < sizeof workloads / sizeof workloads[0]; ++i) {
				Scene s    = workloads[i];
				s.capacity = CANDIDATES / s.width;
				Plan p     = plan(s, state);
				for (s.view = 0; s.view < 2; ++s.view) {
					View v = open_view(s);
					pair(s, v, p, g, diagnostic, 0);
					if (diagnostic && (state & PIPELINE))
						pair(s, v, p, g, true, SWAP_PIPELINE);
					if (diagnostic && (state & GEOMETRY)) {
						pair(s, v, p, g, true, SWAP_VERTEX);
						pair(s, v, p, g, true, SWAP_INDEX);
					}
					close_view(v);
				}
				destroy_layout(device, p.commands, NULL);
			}
			if (g.set)
				destroy_set(device, g.set, NULL);
			for (unsigned i = 0; i < 2; ++i)
				vkDestroyPipeline(device, g.handles[i], NULL);
		}
	}
	teardown();
}

int main(int argc, char **argv)
{
	require(argc == 2, "Usage: execute <fresh readback file>");
	capture = fopen(argv[1], "wbx");
	require(capture != NULL, "Cannot create readback file");
	setvbuf(stdout, NULL, _IOLBF, 0);
	int result = run(experiment);
	require(fclose(capture) == 0, "Cannot close readback file");
	return result;
}
