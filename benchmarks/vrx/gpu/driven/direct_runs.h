#pragma once
/* Independent command recording. Share the device, target, graphics pipeline,
 * allocation helpers and immutable assets. No VRX recording, plan, compiler,
 * dispatch, descriptor cache, submission, replay or frame fences here. */
static unsigned view_bytes(void) { return count * 64 + sizeof(Frustum); }
static unsigned view_pitch(void) { return count * 64 + 128; }
typedef struct {
	VkCommandPool       pool;
	VkCommandBuffer     cmd;
	VkFence             done;
	vkx_buffer_t        upload, uniforms;
	vrx_buffer_handle_t payload;
	VkDescriptorSet     sets[2][3][3];
} DirectSlot;

static struct {
	vkx_t                *vk;
	VkDescriptorPool      descriptors;
	VkPipeline            pipeline[2];
	VkPipelineLayout      layout;
	VkDescriptorSetLayout sets[3];
	DirectSlot            slots[3];
	unsigned              cursor;
} direct;

static VkBuffer native_buffer(vrx_buffer_handle_t h)
{
	const vkx_buffer_t *b = vrx_registry_native(r->backend.resources, h);
	return b->handle;
}

static void bind_direct(VkDescriptorSet set, unsigned binding, VkBuffer buffer, VkDeviceSize size)
{
	VkDescriptorBufferInfo b     = {buffer, 0, size};
	VkWriteDescriptorSet   write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = binding, .descriptorCount = 1, .descriptorType = size == VK_WHOLE_SIZE ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .pBufferInfo = &b};
	vkUpdateDescriptorSets(direct.vk->device, 1, &write, 0, NULL);
}

static void bind_sample(VkDescriptorSet set, unsigned binding, VkImageView view)
{
	VkDescriptorImageInfo image = {images.sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	VkWriteDescriptorSet  write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = binding, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &image};
	vkUpdateDescriptorSets(direct.vk->device, 1, &write, 0, NULL);
}

static void direct_setup(void)
{
	vkx_t               *vk = direct.vk = (vkx_t *)r->backend.state;
	VkDevice             d              = vk->device;
	VkDescriptorPoolSize sizes[]        = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 72}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 18}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 12}};
	assert(VKX(vkCreateDescriptorPool(d, &(VkDescriptorPoolCreateInfo){.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 54, .poolSizeCount = 3, .pPoolSizes = sizes}, NULL, &direct.descriptors)));
	for (unsigned set = 0; set < 3; set++) {
		VkDescriptorSetLayoutBinding bindings[3];
		unsigned                     count = set == 2 ? 1 : 2 + set;
		for (unsigned i = 0; i < count; i++)
			bindings[i] = (VkDescriptorSetLayoutBinding){i, set == 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
		assert(VKX(vkCreateDescriptorSetLayout(d, &(VkDescriptorSetLayoutCreateInfo){.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = count, .pBindings = bindings}, NULL, &direct.sets[set])));
	}
	assert(VKX(vkCreatePipelineLayout(d, &(VkPipelineLayoutCreateInfo){.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 3, .pSetLayouts = direct.sets}, NULL, &direct.layout)));
	for (unsigned k = 0; k < 2; k++) {
		VkShaderModule           m;
		VkShaderModuleCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = k ? sizeof scatter_runs_code : sizeof runs_code, .pCode = k ? scatter_runs_code : runs_code};
		assert(VKX(vkCreateShaderModule(d, &info, NULL, &m)));
		VkComputePipelineCreateInfo p = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main"}, .layout = direct.layout};
		assert(VKX(vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &p, NULL, direct.pipeline + k)));
		vkDestroyShaderModule(d, m, NULL);
	}
	for (unsigned i = 0; i < 3; i++) {
		DirectSlot *slot = direct.slots + i;
		assert(VKX(vkCreateCommandPool(d, &(VkCommandPoolCreateInfo){.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = images.context.gpu.family}, NULL, &slot->pool)));
		assert(VKX(vkAllocateCommandBuffers(d, &(VkCommandBufferAllocateInfo){.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = slot->pool, .commandBufferCount = 1}, &slot->cmd)));
		assert(VKX(vkCreateFence(d, &(VkFenceCreateInfo){.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &slot->done)));
		assert(vkx_buffer(vk, &slot->upload, view_count * view_pitch(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VKX_HOST));
		assert(vkx_buffer(vk, &slot->uniforms, 6 * vk->alignment, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VKX_HOST));
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){view_count * view_pitch(), VRX_BUFFER_STORAGE | VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, NULL, &slot->payload));
		VkBuffer input = native_buffer(slot->payload);
		for (unsigned v = 0; v < view_count; v++) {
			VkDescriptorSetLayout graphics[] = {vk->storage, vk->uniform, vk->materials[2]};
			VkDescriptorSet(*sets)[3]        = slot->sets[v];
			for (unsigned k = 0; k < 3; k++)
				assert(VKX(vkAllocateDescriptorSets(d, &(VkDescriptorSetAllocateInfo){.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = direct.descriptors, .descriptorSetCount = 3, .pSetLayouts = k == 2 ? graphics : direct.sets}, sets[k])));
			bind_direct(sets[0][0], 0, input, VK_WHOLE_SIZE);
			bind_direct(sets[0][0], 1, input, VK_WHOLE_SIZE);
			bind_direct(sets[0][1], 0, native_buffer(visibility.buffers[i][0]), VK_WHOLE_SIZE);
			bind_direct(sets[1][0], 0, native_buffer(visibility.buffers[i][0]), VK_WHOLE_SIZE);
			for (unsigned j = 0; j < 3; j++)
				bind_direct(sets[1][1], j, native_buffer(visibility.buffers[i][j + 1]), VK_WHOLE_SIZE);
			for (unsigned j = 0; j < 2; j++)
				bind_direct(sets[j][2], 0, slot->uniforms.handle, 32);
			bind_direct(sets[2][0], 0, input, VK_WHOLE_SIZE);
			bind_direct(sets[2][0], 1, native_buffer(visibility.buffers[i][3]), VK_WHOLE_SIZE);
			bind_direct(sets[2][1], 0, slot->uniforms.handle, 64);
			for (unsigned j = 0; j < 2; j++)
				bind_sample(sets[2][2], j, v && j && visibility.second_material ? images.blue.view : images.red.view);
			uint8_t  *base = (uint8_t *)slot->uniforms.mapped + v * vk->alignment * 3;
			uint32_t *a = (void *)base, *b = (void *)(base + vk->alignment);
			a[0] = v * view_pitch() / 4;
			a[1] = a[0] + count * 16;
			a[4] = count * 16;
			a[5] = sizeof(Frustum) / 4;
			for (unsigned j = 0; j < 4; j++) {
				b[j]     = output_offset(&visibility, v, MASK + j) / 4;
				b[4 + j] = visibility.sizes[j] / 4;
			}
			a[2]                                    = b[0];
			a[6]                                    = b[4];
			*(uint32_t *)(base + 2 * vk->alignment) = b[3] / 4;
		}
	}
}

static void direct_close(void)
{
	vkx_t   *vk = direct.vk;
	VkDevice d  = vk->device;
	vkDestroyDescriptorPool(d, direct.descriptors, NULL);
	for (unsigned i = 0; i < 3; i++) {
		DirectSlot *s = direct.slots + i;
		vkDestroyCommandPool(d, s->pool, NULL);
		vkDestroyFence(d, s->done, NULL);
		vkx_free(vk, &s->upload);
		vkx_free(vk, &s->uniforms);
		assert(vrx_renderer_release_buffer(r, s->payload));
	}
	for (unsigned i = 0; i < 2; i++)
		vkDestroyPipeline(d, direct.pipeline[i], NULL);
	vkDestroyPipelineLayout(d, direct.layout, NULL);
	for (unsigned i = 0; i < 3; i++)
		vkDestroyDescriptorSetLayout(d, direct.sets[i], NULL);
}

static void target_barrier(VkCommandBuffer cmd, unsigned phase)
{
	VkImageLayout        color   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .image = images.context.target.image, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .oldLayout = phase ? color : VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = phase == 2 ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : color, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = phase == 2 ? VK_ACCESS_TRANSFER_READ_BIT : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
	phase == 2 ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void direct_record(DirectSlot *s)
{
	vkx_t          *vk  = direct.vk;
	VkCommandBuffer cmd = s->cmd;
	assert(VKX(vkResetCommandPool(vk->device, s->pool, 0)));
	assert(VKX(vkBeginCommandBuffer(cmd, &(VkCommandBufferBeginInfo){.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT})));
	VkBufferCopy copy[] = {{0, 0, view_bytes()}, {view_pitch(), view_pitch(), view_bytes()}};
	vkCmdCopyBuffer(cmd, s->upload.handle, native_buffer(s->payload), view_count, copy);
	VkMemoryBarrier memory = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 1, &memory, 0, NULL, 0, NULL);
	for (unsigned k = 0; k < 2; k++) {
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, direct.pipeline[k]);
		for (unsigned v = 0; v < view_count; v++) {
			uint32_t offset = (3 * v + k) * vk->alignment;
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, direct.layout, 0, 3, s->sets[v][k], 1, &offset);
			vkCmdDispatch(cmd, visibility.groups, 1, 1);
		}
		memory.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
		memory.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &memory, 0, NULL, 0, NULL);
	}
	for (unsigned v = 0; v < view_count; v++) {
		target_barrier(cmd, v);
		VkRenderingAttachmentInfo color = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = images.context.target.view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = v ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue.color.float32 = {0, 0, 1, 1}};
		VkRenderingInfo           pass  = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea.extent = {SIDE, SIDE}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &color};
		vkCmdBeginRendering(cmd, &pass);
		vkCmdSetViewport(cmd, 0, 1, &(VkViewport){0, SIDE, SIDE, -SIDE, 0, 1});
		vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk->views.pipelines[vrx_binding_slot((v ? second_draw : draw).pipeline.id)].pipeline);
		uint32_t offset = (3 * v + 2) * vk->alignment;
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk->layouts[2], 0, 3, s->sets[v][2], 1, &offset);
		VkBuffer vertex = native_buffer(vertices);
		vkCmdBindVertexBuffers(cmd, 0, 1, &vertex, &(VkDeviceSize){0});
		vkCmdBindIndexBuffer(cmd, native_buffer(indices), 0, VK_INDEX_TYPE_UINT16);
		VkBuffer buffer = native_buffer(visibility.buffers[s - direct.slots][COMMAND - MASK]);
		unsigned count = output_offset(&visibility, v, COMMAND), capacity = visibility.commands;
		if (visibility.mode == VRX_INDIRECT_COUNTED)
			vkCmdDrawIndexedIndirectCount(cmd, buffer, count + 8, buffer, count, capacity, 20);
		else if (visibility.mode == VRX_INDIRECT_FIXED)
			vkCmdDrawIndexedIndirect(cmd, buffer, count + 8, capacity, 20);
		else
			for (unsigned j = 0; j < capacity; j++)
				vkCmdDrawIndexedIndirect(cmd, buffer, count + 8 + 20 * j, 1, 20);
		vkCmdEndRendering(cmd);
	}
	target_barrier(cmd, 2);
	assert(VKX(vkEndCommandBuffer(cmd)));
}

static Frame direct_frame(Frame f, const Frustum views[2], uint64_t start, uint64_t prepared, FILE *file, bool drained)
{
	unsigned    i = direct.cursor++ % 3;
	DirectSlot *s = direct.slots + i;
	VkDevice    d = direct.vk->device;
	assert(VKX(vkWaitForFences(d, 1, &s->done, VK_TRUE, UINT64_MAX)));
	assert(VKX(vkResetFences(d, 1, &s->done)));
	uint64_t bound = SDL_GetTicksNS();
	for (unsigned v = 0; v < view_count; v++) {
		uint8_t *dst = (uint8_t *)s->upload.mapped + v * view_pitch();
		memcpy(dst, objects, count * 64);
		memcpy(dst + count * 64, views + v, sizeof(Frustum));
	}
	uint64_t packed = SDL_GetTicksNS();
	direct_record(s);
	uint64_t recorded = SDL_GetTicksNS();
	assert(VKX(vkQueueSubmit(images.queue, 1, &(VkSubmitInfo){.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &s->cmd}, s->done)));
	uint64_t submitted = SDL_GetTicksNS();
	if (drained)
		drain();
	f.wall    = SDL_GetTicksNS() - start;
	f.prepare = prepared - start;
	f.pack    = packed - bound;
	f.record  = bound - prepared;
	f.replay  = recorded - packed;
	f.submit  = submitted - recorded;
	f.stats   = (vrx_compile_stats_t){.emitted_draws = view_count, .emitted_copies = view_count, .transferred_bytes = view_count * view_bytes(), .dispatches = 2 * view_count};
	if (file) {
		vrx_version_t uploads[4] = {0};
		for (unsigned v = 0; v < view_count; v++) {
			uploads[2 * v].extent.buffer     = (vrx_buffer_slice_t){s->payload, v * view_pitch(), count * 64};
			uploads[2 * v + 1].extent.buffer = (vrx_buffer_slice_t){s->payload, v * view_pitch() + count * 64, sizeof(Frustum)};
		}
		inspect(file, i, &f, views, uploads, (vrx_buffer_slice_t){0});
	}
	return f;
}
