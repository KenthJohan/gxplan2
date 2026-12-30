#include "internal.h"
#include <string.h>

static bool pool(vkx_t *s, vkx_slot_t *slot, uint32_t span, uint32_t dispatches, uint32_t generated)
{
	/* Every material index has one immutable pair array for this submission.
	 * Forget all sets before a different generation can reuse an index. */
	if (slot->descriptors && span <= slot->material_capacity && dispatches <= slot->dispatch_capacity && generated <= slot->generated_capacity) {
		if (span)
			memset(slot->materials, 0, span * sizeof(*slot->materials));
		return VKX(vkResetDescriptorPool(s->device, slot->descriptors, 0));
	}
	VkDescriptorPoolSize       sizes[]   = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 * (VRX_BUFFER_SLOTS + generated) + dispatches * VRX_COMPUTE_BINDINGS}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1 + dispatches},
	        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, span * VKX_SAMPLERS}};
	VkDescriptorPoolCreateInfo info      = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1 + VRX_BUFFER_SLOTS + generated + span + 3 * dispatches, .poolSizeCount = span ? 3 : 2, .pPoolSizes = sizes};
	VkDescriptorSet           *materials = span ? calloc(span, sizeof(*materials)) : NULL;
	if (span && !materials)
		return SDL_OutOfMemory();
	VkDescriptorPool next;
	if (!VKX(vkCreateDescriptorPool(s->device, &info, NULL, &next))) {
		free(materials);
		return false;
	}
	vkDestroyDescriptorPool(s->device, slot->descriptors, NULL);
	free(slot->materials);
	slot->descriptors        = next;
	slot->materials          = materials;
	slot->material_capacity  = span;
	slot->dispatch_capacity  = dispatches;
	slot->generated_capacity = generated;
	return true;
}

bool vkx_allocate_set(vkx_t *s, vkx_slot_t *slot, VkDescriptorSetLayout layout, VkDescriptorSet *set)
{
	VkDescriptorSetAllocateInfo alloc = {
	.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
	.descriptorPool     = slot->descriptors,
	.descriptorSetCount = 1,
	.pSetLayouts        = &layout};
	return VKX(vkAllocateDescriptorSets(s->device, &alloc, set));
}

bool vkx_prepare(vkx_t *s, vkx_slot_t *slot, const vrx_validated_frame_t *frame)
{
	if (!pool(s, slot, frame->material_span, frame->dispatches, frame->generated_bindings))
		return false;
	memset(slot->storage_sets, 0, sizeof(slot->storage_sets));
	if (!frame->uniform_count)
		return true;
	if (frame->uniform_count > UINT32_MAX / s->alignment)
		return SDL_SetError("Vulkan dynamic uniform offsets exhausted");
	if (frame->uniform_count > slot->uniform_capacity) {
		vkx_buffer_t next = {0};
		if (!vkx_buffer(s, &next, frame->uniform_count * s->alignment, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VKX_HOST))
			return false;
		vkx_free(s, &slot->uniforms);
		slot->uniforms         = next;
		slot->uniform_capacity = frame->uniform_count;
	}
	if (!vkx_allocate_set(s, slot, s->uniform, &slot->uniform_set))
		return false;
	VkDescriptorBufferInfo uniform = {slot->uniforms.handle, 0, 64};
	VkWriteDescriptorSet   write   = {
	    .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
	    .dstSet          = slot->uniform_set,
	    .descriptorCount = 1,
	    .descriptorType  = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
	    .pBufferInfo     = &uniform};
	vkUpdateDescriptorSets(s->device, 1, &write, 0, NULL);
	return true;
}

bool vkx_bind_storage(vkx_t *s, vkx_slot_t *slot, VkPipelineLayout layout, uint32_t index, VkBuffer payload, VkBuffer records)
{
	/* Only the fixed frame index stream is keyed by payload alone. */
	VkDescriptorSet  current = VK_NULL_HANDLE;
	VkDescriptorSet *set     = index == VRX_BUFFER_SLOTS ? &current : &slot->storage_sets[index];
	if (!*set) {
		if (!vkx_allocate_set(s, slot, s->storage, set))
			return false;
		VkDescriptorBufferInfo info[] = {{payload, 0, VK_WHOLE_SIZE}, {records, 0, VK_WHOLE_SIZE}};
		VkWriteDescriptorSet   writes[2];
		for (unsigned i = 0; i < 2; ++i)
			writes[i] = (VkWriteDescriptorSet){
			.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet          = *set,
			.dstBinding      = i,
			.descriptorCount = 1,
			.descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.pBufferInfo     = info + i};
		vkUpdateDescriptorSets(s->device, 2, writes, 0, NULL);
	}
	vkCmdBindDescriptorSets(slot->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, set, 0, NULL);
	return true;
}

bool vkx_bind_material(vkx_t *s, vkx_slot_t *slot, VkPipelineLayout layout, uint32_t id)
{
	const vrx_vulkan_material_t *m = &s->views.materials[id];
	if (!m->count)
		return true;
	VkDescriptorSet *set = &slot->materials[id];
	if (!*set) {
		if (!vkx_allocate_set(s, slot, s->materials[m->count], set))
			return false;
		VkDescriptorImageInfo images[VKX_SAMPLERS];
		VkWriteDescriptorSet  writes[VKX_SAMPLERS];
		for (uint32_t i = 0; i < m->count; i++) {
			images[i] = (VkDescriptorImageInfo){m->pairs[i].sampler, m->pairs[i].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			writes[i] = (VkWriteDescriptorSet){
			.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet          = *set,
			.dstBinding      = i,
			.descriptorCount = 1,
			.descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.pImageInfo      = &images[i]};
		}
		vkUpdateDescriptorSets(s->device, m->count, writes, 0, NULL);
	}
	vkCmdBindDescriptorSets(slot->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 1, set, 0, NULL);
	return true;
}
