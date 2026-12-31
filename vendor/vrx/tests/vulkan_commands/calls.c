/* These are the loader symbols used by replay.c, descriptors.c and compute.c.
 * Copy operands at the call site. Descriptor and uniform bytes are resolved
 * after recording, since the GPU would see the final contents. */
#include "recording.h"

Recording                    recording;
static VkDescriptorSetLayout layouts[MAX_SETS + 1];
static unsigned              compute_layouts;

static Call *append(VkCommandBuffer cmd, Kind kind)
{
	CHECK(cmd == (VkCommandBuffer)&recording && recording.count < MAX_CALLS);
	Call *call = &recording.calls[recording.count++];
	call->kind = kind;
	return call;
}

static Buffer name(VkBuffer buffer)
{
	CHECK((uintptr_t)buffer >= STAGING && (uintptr_t)buffer <= RECORDS);
	return (Buffer)(uintptr_t)buffer;
}

void vkCmdCopyBuffer(VkCommandBuffer cmd, VkBuffer src, VkBuffer dst, uint32_t count, const VkBufferCopy *ranges)
{
	CHECK(count);
	for (unsigned i = 0; i < count; ++i) {
		Call *c        = append(cmd, COPY);
		c->copy.src    = name(src);
		c->copy.dst    = name(dst);
		c->copy.region = ranges[i];
	}
}

void vkCmdPipelineBarrier(VkCommandBuffer cmd, VkPipelineStageFlags src, VkPipelineStageFlags dst, VkDependencyFlags flags,
uint32_t memories, const VkMemoryBarrier *memory, uint32_t buffers, const VkBufferMemoryBarrier *buffer,
uint32_t images, const VkImageMemoryBarrier *image)
{
	CHECK(!flags && !buffers && !buffer);
	if (!memories && !images)
		append(cmd, BARRIER)->barrier = (Barrier){.from = src, .to = dst};
	for (unsigned i = 0; i < memories; ++i) {
		CHECK(memory[i].sType == VK_STRUCTURE_TYPE_MEMORY_BARRIER);
		append(cmd, BARRIER)->barrier = (Barrier){.from = src, .to = dst, .writes = memory[i].srcAccessMask, .accesses = memory[i].dstAccessMask};
	}
	for (unsigned i = 0; i < images; ++i) {
		const VkImageMemoryBarrier *b     = image + i;
		VkImageSubresourceRange     range = b->subresourceRange;
		CHECK(b->sType == VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER && b->image == (VkImage)1);
		CHECK(b->srcQueueFamilyIndex == VK_QUEUE_FAMILY_IGNORED && b->dstQueueFamilyIndex == VK_QUEUE_FAMILY_IGNORED);
		CHECK(range.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT && !range.baseMipLevel && range.levelCount == 1 && !range.baseArrayLayer && range.layerCount == 1);
		append(cmd, TRANSITION)->barrier = (Barrier){src, dst, b->srcAccessMask, b->dstAccessMask, b->oldLayout, b->newLayout};
	}
}

static bool area(VkRect2D rect)
{
	return !rect.offset.x && !rect.offset.y && rect.extent.width == WIDTH && rect.extent.height == HEIGHT;
}

void vkCmdBeginRendering(VkCommandBuffer cmd, const VkRenderingInfo *info)
{
	CHECK(info->sType == VK_STRUCTURE_TYPE_RENDERING_INFO && !info->flags && info->layerCount == 1 && !info->viewMask);
	CHECK(area(info->renderArea) && info->colorAttachmentCount == 1 && !info->pDepthAttachment && !info->pStencilAttachment);
	const VkRenderingAttachmentInfo *a = info->pColorAttachments;
	CHECK(a->sType == VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO && a->imageView == (VkImageView)1);
	CHECK(a->imageLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL && !a->resolveMode);
	CHECK(a->loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR && a->storeOp == VK_ATTACHMENT_STORE_OP_STORE);
	CHECK(!memcmp(a->clearValue.color.float32, (float[4]){0}, 4 * sizeof(float)));
	append(cmd, BEGIN);
}

void vkCmdEndRendering(VkCommandBuffer cmd) { append(cmd, END); }

void vkCmdSetViewport(VkCommandBuffer cmd, uint32_t first, uint32_t count, const VkViewport *v)
{
	CHECK(!first && count == 1 && v->x == 0 && v->y == HEIGHT && v->width == WIDTH && v->height == -HEIGHT);
	CHECK(v->minDepth == 0 && v->maxDepth == 1);
	append(cmd, VIEWPORT);
}

void vkCmdSetScissor(VkCommandBuffer cmd, uint32_t first, uint32_t count, const VkRect2D *rect)
{
	CHECK(!first && count == 1 && area(*rect));
	append(cmd, SCISSOR);
}

void vkCmdBindPipeline(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipeline pipeline)
{
	if (point == VK_PIPELINE_BIND_POINT_COMPUTE) {
		CHECK(pipeline == (VkPipeline)10);
		append(cmd, COMPUTE_PIPELINE);
	} else {
		CHECK(point == VK_PIPELINE_BIND_POINT_GRAPHICS && pipeline && (uintptr_t)pipeline <= EFFECT_PIPELINE + 1);
		append(cmd, PIPELINE)->pipeline = (uintptr_t)pipeline - 1;
	}
}

void vkCmdBindVertexBuffers(VkCommandBuffer cmd, uint32_t first, uint32_t count, const VkBuffer *buffers, const VkDeviceSize *offsets)
{
	CHECK(!first && count == 1);
	Call *c        = append(cmd, VERTICES_BIND);
	c->bind.buffer = name(*buffers);
	c->bind.offset = *offsets;
}

void vkCmdBindIndexBuffer(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, VkIndexType type)
{
	Call *c        = append(cmd, INDICES_BIND);
	c->bind.buffer = name(buffer);
	c->bind.offset = offset;
	c->bind.type   = type;
}

void vkCmdDrawIndexed(VkCommandBuffer cmd, uint32_t indices, uint32_t instances, uint32_t first, int32_t vertex, uint32_t base)
{
	append(cmd, DRAW)->draw = (VkDrawIndexedIndirectCommand){indices, instances, first, vertex, base};
}

void vkCmdDraw(VkCommandBuffer cmd, uint32_t vertices, uint32_t instances, uint32_t first, uint32_t base)
{
	(void)cmd;
	(void)vertices;
	(void)instances;
	(void)first;
	(void)base;
	CHECK(false && "all fixture draws are indexed");
}

void vkCmdDrawIndexedIndirect(VkCommandBuffer cmd, VkBuffer args, VkDeviceSize offset, uint32_t count, uint32_t stride)
{
	append(cmd, INDIRECT)->indirect = (Indirect){name(args), NONE, offset, 0, count, stride};
}

void vkCmdDrawIndexedIndirectCount(VkCommandBuffer cmd, VkBuffer args, VkDeviceSize offset, VkBuffer count_buffer, VkDeviceSize count_offset, uint32_t maximum, uint32_t stride)
{
	append(cmd, INDIRECT_COUNT)->indirect = (Indirect){name(args), name(count_buffer), offset, count_offset, maximum, stride};
}

void vkCmdDispatch(VkCommandBuffer cmd, uint32_t x, uint32_t y, uint32_t z)
{
	Call *c      = append(cmd, DISPATCH);
	c->groups[0] = x;
	c->groups[1] = y;
	c->groups[2] = z;
}

static unsigned set_id(VkDescriptorSet set)
{
	CHECK(set && (uintptr_t)set <= recording.allocated);
	return (uintptr_t)set;
}

VkResult vkAllocateDescriptorSets(VkDevice device, const VkDescriptorSetAllocateInfo *info, VkDescriptorSet *set)
{
	CHECK(device && info->descriptorPool && info->descriptorSetCount == 1 && recording.allocated < MAX_SETS);
	unsigned id = ++recording.allocated;
	layouts[id] = *info->pSetLayouts;
	*set        = (VkDescriptorSet)(uintptr_t)id;
	return VK_SUCCESS;
}

void vkUpdateDescriptorSets(VkDevice device, uint32_t count, const VkWriteDescriptorSet *writes, uint32_t copies, const VkCopyDescriptorSet *copy)
{
	CHECK(device && !copies && !copy);
	for (unsigned i = 0; i < count; ++i) {
		const VkWriteDescriptorSet *w       = writes + i;
		unsigned                    id      = set_id(w->dstSet);
		bool                        uniform = layouts[id] == (VkDescriptorSetLayout)2 || layouts[id] == (VkDescriptorSetLayout)5;
		CHECK(w->sType == VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET && w->descriptorCount == 1 && !w->dstArrayElement);
		CHECK(w->descriptorType == (uniform ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER));
		CHECK(w->dstBinding < VRX_COMPUTE_BINDINGS);
		const VkDescriptorBufferInfo *b   = w->pBufferInfo;
		recording.sets[id][w->dstBinding] = (Range){name(b->buffer), b->offset, b->range};
	}
}

void vkCmdBindDescriptorSets(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipelineLayout layout, uint32_t first,
uint32_t count, const VkDescriptorSet *sets, uint32_t dynamics, const uint32_t *offsets)
{
	bool compute = point == VK_PIPELINE_BIND_POINT_COMPUTE;
	CHECK(compute || point == VK_PIPELINE_BIND_POINT_GRAPHICS);
	CHECK(layout == (compute ? (VkPipelineLayout)2 : (VkPipelineLayout)1));
	CHECK(compute ? (!first && count == 3) : (first <= 1 && count && first + count <= 2));
	CHECK(dynamics == (compute || first + count == 2));
	Call *c = append(cmd, compute ? COMPUTE_SETS : first ? UNIFORM_SET :
	                                                       STORAGE_SET);
	for (unsigned i = 0; i < count; ++i) {
		unsigned id = set_id(sets[i]);
		CHECK((uintptr_t)layouts[id] == (compute ? 3 : 1) + first + i);
		c->sets.ids[i] = id;
	}
	if (dynamics)
		c->sets.dynamic = *offsets;
}

/* Fake allocation handles for the real descriptor and compute paths. */
VkResult vkCreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo *info, const VkAllocationCallbacks *allocator, VkDescriptorPool *pool)
{
	CHECK(device && info->maxSets && !allocator);
	*pool = (VkDescriptorPool)1;
	return VK_SUCCESS;
}

VkResult vkResetDescriptorPool(VkDevice device, VkDescriptorPool pool, VkDescriptorPoolResetFlags flags)
{
	CHECK(device && pool && !flags);
	return VK_SUCCESS;
}

VkResult vkCreateDescriptorSetLayout(VkDevice device, const VkDescriptorSetLayoutCreateInfo *info, const VkAllocationCallbacks *allocator, VkDescriptorSetLayout *out)
{
	CHECK(device && !allocator && compute_layouts < 3);
	CHECK(info->bindingCount == (compute_layouts == 1 ? 3u : 1u));
	*out = (VkDescriptorSetLayout)(uintptr_t)(3 + compute_layouts++);
	return VK_SUCCESS;
}

VkResult vkCreatePipelineLayout(VkDevice device, const VkPipelineLayoutCreateInfo *info, const VkAllocationCallbacks *allocator, VkPipelineLayout *out)
{
	CHECK(device && !allocator && info->setLayoutCount == 3 && compute_layouts == 3);
	for (unsigned i = 0; i < 3; ++i)
		CHECK((uintptr_t)info->pSetLayouts[i] == 3 + i);
	compute_layouts = 0;
	*out            = (VkPipelineLayout)2;
	return VK_SUCCESS;
}

VkResult vkCreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo *info, const VkAllocationCallbacks *allocator, VkShaderModule *out)
{
	CHECK(device && !allocator && info->codeSize);
	*out = (VkShaderModule)1;
	return VK_SUCCESS;
}

VkResult vkCreateComputePipelines(VkDevice device, VkPipelineCache cache, uint32_t count, const VkComputePipelineCreateInfo *info,
const VkAllocationCallbacks *allocator, VkPipeline *out)
{
	CHECK(device && !cache && count == 1 && info->layout == (VkPipelineLayout)2 && !allocator);
	*out = (VkPipeline)10;
	return VK_SUCCESS;
}

#define DESTROY(type)                                                                              \
	void vkDestroy##type(VkDevice device, Vk##type handle, const VkAllocationCallbacks *allocator) \
	{                                                                                              \
		CHECK(device && !allocator);                                                               \
		(void)handle;                                                                              \
	}
DESTROY(DescriptorPool)
DESTROY(DescriptorSetLayout)
DESTROY(PipelineLayout)
DESTROY(ShaderModule)
DESTROY(Pipeline)
