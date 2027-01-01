#include "internal.h"
#include <string.h>

/* Sets zero and one mirror SDL's read-only and writable storage bindings.
 * The third set points at the slot's dynamic range uniforms. */
typedef struct {
	VkPipeline            pipeline;
	VkPipelineLayout      layout;
	VkDescriptorSetLayout sets[3];
} compute_t;

void vkx_destroy_compute(void *context, void *native)
{
	vkx_t     *s = context;
	compute_t *p = native;
	vkDestroyPipeline(s->device, p->pipeline, NULL);
	vkDestroyPipelineLayout(s->device, p->layout, NULL);
	for (unsigned i = 0; i < 3; ++i)
		vkDestroyDescriptorSetLayout(s->device, p->sets[i], NULL);
	free(p);
}

void *vkx_create_compute(vrx_backend_state_t *base, const vrx_compute_desc_t *d, const uint32_t local[3])
{
	(void)local;
	vkx_t     *s = (vkx_t *)base;
	compute_t *p = calloc(1, sizeof(*p));
	if (!p) {
		SDL_OutOfMemory();
		return NULL;
	}
	uint32_t counts[] = {d->reads, d->writes, 1};
	for (unsigned i = 0; i < 3; ++i) {
		VkDescriptorSetLayoutBinding bindings[VRX_COMPUTE_BINDINGS];
		for (unsigned j = 0; j < counts[i]; ++j)
			bindings[j] = (VkDescriptorSetLayoutBinding){
			.binding         = j,
			.descriptorCount = 1,
			.stageFlags      = VK_SHADER_STAGE_COMPUTE_BIT,
			.descriptorType  = i == 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			};
		VkDescriptorSetLayoutCreateInfo info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = counts[i], .pBindings = bindings};
		if (!VKX(vkCreateDescriptorSetLayout(s->device, &info, NULL, &p->sets[i])))
			goto fail;
	}
	VkPipelineLayoutCreateInfo layout = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 3, .pSetLayouts = p->sets};
	if (!VKX(vkCreatePipelineLayout(s->device, &layout, NULL, &p->layout)))
		goto fail;
	VkShaderModuleCreateInfo module = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = d->code_bytes, .pCode = d->code};
	VkShaderModule           shader;
	if (!VKX(vkCreateShaderModule(s->device, &module, NULL, &shader)))
		goto fail;
	VkComputePipelineCreateInfo info = {
	.sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
	.layout = p->layout,
	.stage  = {
	 .sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
	 .stage  = VK_SHADER_STAGE_COMPUTE_BIT,
	 .module = shader,
	 .pName  = "main",
    },
	};
	bool ok = VKX(vkCreateComputePipelines(s->device, VK_NULL_HANDLE, 1, &info, NULL, &p->pipeline));
	vkDestroyShaderModule(s->device, shader, NULL);
	if (ok)
		return p;
fail:
	vkx_destroy_compute(s, p);
	return NULL;
}

bool vkx_dispatch(const vrx_backend_t *b, vkx_slot_t *slot, const vrx_t2cmd_dispatch_t *cmd, uint32_t offset)
{
	vkx_t                        *s     = (vkx_t *)b->state;
	const vrx_compute_registry_t *c     = &s->base.compute;
	const compute_t              *p     = vrx_pool_native(&c->pool, cmd->pipeline.id);
	unsigned                      index = vrx_binding_slot(cmd->pipeline.id);
	unsigned                      reads = c->reads[index], n = reads + c->writes[index];
	VkDescriptorSet               sets[3];
	for (unsigned i = 0; i < 3; ++i)
		if (!vkx_allocate_set(s, slot, p->sets[i], &sets[i]))
			return false;
	vrx_compute_ranges_t ranges = vrx_compute_ranges(cmd);
	memcpy((uint8_t *)slot->uniforms.mapped + offset, &ranges, sizeof(ranges));
	VkDescriptorBufferInfo buffers[VRX_COMPUTE_BINDINGS + 1];
	VkWriteDescriptorSet   writes[VRX_COMPUTE_BINDINGS + 1];
	for (unsigned i = 0; i <= n; ++i) {
		bool                uniform = i == n;
		const vkx_buffer_t *buffer  = uniform ? &slot->uniforms : vrx_registry_native(b->resources, cmd->buffers[i].buffer);
		buffers[i]                  = (VkDescriptorBufferInfo){buffer->handle, 0, uniform ? sizeof(ranges) : (VkDeviceSize)cmd->buffers[i].byte_offset + cmd->buffers[i].byte_size};
		unsigned set                = uniform ? 2 : (unsigned)(i >= reads);
		unsigned binding            = uniform ? 0 : i - (set ? reads : 0);
		writes[i]                   = (VkWriteDescriptorSet){
		                  .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		                  .dstSet          = sets[set],
		                  .dstBinding      = binding,
		                  .descriptorCount = 1,
		                  .descriptorType  = uniform ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
		                  .pBufferInfo     = buffers + i,
        };
	}
	vkUpdateDescriptorSets(s->device, n + 1, writes, 0, NULL);
	vkCmdBindPipeline(slot->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p->pipeline);
	vkCmdBindDescriptorSets(slot->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p->layout, 0, 3, sets, 1, &offset);

	/* Queue-wide availability and visibility for RAW and WAW. Include readers
	 * in both execution scopes for WAR, also across command buffers. */
	const VkPipelineStageFlags graphics = VK_PIPELINE_STAGE_VERTEX_INPUT_BIT |
	                                      VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT;
	const VkPipelineStageFlags compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
	VkMemoryBarrier            memory  = {
	            .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
	            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT,
	            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
	vkCmdPipelineBarrier(slot->cmd, VK_PIPELINE_STAGE_TRANSFER_BIT | graphics | compute, compute, 0, 1, &memory, 0, NULL, 0, NULL);
	vkCmdDispatch(slot->cmd, cmd->groups[0], cmd->groups[1], cmd->groups[2]);
	memory.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
	memory.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT |
	                       VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
	vkCmdPipelineBarrier(slot->cmd, compute, VK_PIPELINE_STAGE_TRANSFER_BIT | graphics, 0, 1, &memory, 0, NULL, 0, NULL);
	return true;
}
