/* Matched CPU-grouped and device-generated indexed commands. No timers. */
#include "matched.h"

static Image  target;
static Buffer pixels[2];

static Buffer preprocessing(VkGeneratedCommandsInfoEXT *info)
{
	VkMemoryRequirements r = scratch_requirements(info);
	printf(" scratch=%" PRIu64 " alignment=%" PRIu64 " types=%#x", r.size, r.alignment, r.memoryTypeBits);
	if (!r.size) {
		printf(" address=0 bytes=0");
		return (Buffer){0};
	}
	Buffer b = allocate_scratch(info, r);
	printf(" address=%" PRIu64 " bytes=%" PRIu64, info->preprocessAddress, info->preprocessSize);
	return b;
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
	Parameters                         params = parameters(s, v, p, args.address + offset, swap);
	VkGeneratedCommandsPipelineInfoEXT fixed  = {TYPE(GENERATED_COMMANDS_PIPELINE_INFO_EXT), .pipeline = g.handles[0]};
	VkGeneratedCommandsInfoEXT         info   = {
    TYPE(GENERATED_COMMANDS_INFO_EXT), .pNext = g.set ? NULL : &fixed, .shaderStages = GRAPHICS,
	          .indirectExecutionSet = g.set, .indirectCommandsLayout = p.commands, .indirectAddress = stream.address, .indirectAddressSize = stream.size,
	          .maxSequenceCount = p.groups, .maxDrawCount = p.max_draws};
	printf("scene=%u view=%u counted=%u state=%u diagnostic=%u swap=%u groups=%u draws=%u stride=%u args=%" PRIu64 " vb=%" PRIu64 " ib=%" PRIu64,
	s.scene, s.view, s.counted, p.state, diagnostic, swap, p.groups, p.max_draws, p.stride, params.arguments, params.vertices, params.indices);
	printf(" counter=%" PRIu64, s.counted ? counts.address : 0);
	Buffer scratch = preprocessing(&info);
	begin();
	produce(cmd, v, p, &params, segmented);
	start_pass(cmd, target, v, g, true);
	Group list[p.groups];
	Call  trace[p.groups];
	partition(s, p, list);
	grouped(cmd, s, v, p, g, counts, args, offset, list, trace);
	require(fwrite(trace, sizeof trace, 1, capture) == 1, "Cannot write CPU calls");
	end_pass(cmd, target, pixels[0]);
	start_pass(cmd, target, v, g, true);
	execute(cmd, VK_FALSE, &info);
	end_pass(cmd, target, pixels[1]);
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
	require(multi_draw && first_instance && indirect_count && limits.deviceGeneratedCommandsMultiDrawIndirectCount, "Missing matched indirect controls");
	bool selection = (limits.supportedIndirectCommandsShaderStagesPipelineBinding & GRAPHICS) == GRAPHICS && limits.maxIndirectPipelineCount >= 2;
	printf("graphicsSet=%u uniformBase=%d dynamicStride=8\n", selection, BASE);
	for (unsigned i = 0; i < 2; ++i)
		pixels[i] = host(4 * SIDE * SIDE, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
	target = image(SIDE, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
	setup(1);
	for (unsigned diagnostic = 0; diagnostic < 2; ++diagnostic) {
		for (unsigned state = 0; state < 4; ++state) {
			if ((state & PIPELINE) && !selection)
				continue;
			Graphics g = graphics(state & PIPELINE, diagnostic);
			for (size_t i = 0; i < sizeof workloads / sizeof workloads[0]; ++i) {
				Scene s    = workloads[i];
				s.capacity = CANDIDATES / s.width;
				Plan p     = plan(s, state, false);
				for (s.view = 0; s.view < 2; ++s.view) {
					View v = open_view(s, true);
					pair(s, v, p, g, diagnostic, 0);
					if (diagnostic && (state & PIPELINE))
						pair(s, v, p, g, true, SWAP_PIPELINE);
					if (diagnostic && (state & GEOMETRY)) {
						pair(s, v, p, g, true, SWAP_VERTEX);
						pair(s, v, p, g, true, SWAP_INDEX);
					}
					VK(vkResetDescriptorPool(device, descriptors, 0));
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
	release_image(target);
	for (unsigned i = 0; i < 2; ++i)
		release(pixels[i]);
	teardown();
}

int main(int argc, char **argv)
{
	require(argc == 2, "Usage: execute <fresh readback file>");
	capture = fopen(argv[1], "wbx");
	require(capture != NULL, "Cannot create readback file");
	setvbuf(stdout, NULL, _IOLBF, 0);
	int result = run(experiment, CHECK_LAYOUTS);
	require(fclose(capture) == 0, "Cannot close readback file");
	return result;
}
