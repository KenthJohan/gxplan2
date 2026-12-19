#pragma once
#include <stdlib.h>
#include "placement.h"

/* Included only by the untimed external layer. Expected addresses come
 * from the workload and draw ordinal, independently of the renderer. */
static struct {
	bool                             enabled, direct, first, base, material_order, push;
	unsigned                         meshes, stride, per_page;
	VkBuffer                         vertices, indices;
	VkDeviceSize                     vertex, index;
	uint32_t                         checks[MAX_RECORDINGS], writes[MAX_RECORDINGS], uniforms[MAX_RECORDINGS], images[MAX_RECORDINGS], pushes[MAX_RECORDINGS];
	VkPhysicalDeviceMemoryProperties memory;
	PlacementAudit                   uploads[MAX_RECORDINGS];
	struct {
		VkBuffer              buffer;
		VkMemoryPropertyFlags flags;
	} bindings[16384];
	unsigned used;
} audit;

/* The latest bind supersedes an old use of a recycled native handle. */
static VkMemoryPropertyFlags source_flags(VkBuffer buffer)
{
	for (unsigned i = audit.used; i > 0; i--)
		if (audit.bindings[i - 1].buffer == buffer)
			return audit.bindings[i - 1].flags;
	return UINT32_MAX;
}

static void audit_init(const VkPhysicalDeviceLimits *limits)
{
	const char *name = getenv("VRX_AUDIT_DIRECT");
	audit.direct     = name != NULL;
	if (!name)
		name = getenv("VRX_AUDIT_UNIQUE");
	if (!name)
		return;
	bool slices          = !strcmp(name, "slices") || !strcmp(name, "local-slices-push");
	audit.enabled        = true;
	audit.first          = !slices && strcmp(name, "base-vertex");
	audit.base           = !slices && strcmp(name, "first-index");
	audit.material_order = !strcmp(name, "material");
	audit.push           = !strcmp(name, "push") || !strcmp(name, "local-slices-push");
	audit.stride         = limits->minUniformBufferOffsetAlignment;
	if (audit.stride < 4)
		audit.stride = 4;
	audit.per_page = (32768 - 4096 - 1) / audit.stride;
	assert(audit.per_page);
}

static void audit_copy(VkBuffer src, VkBuffer dst, uint32_t count, const VkBufferCopy *copy)
{
	track_copies(&audit.uploads[recordings], source_flags(src), source_flags(dst), count, copy);
	if (!audit.enabled || audit.indices)
		return;
	/* Resident address tests initialize vertices then local indices. */
	assert(count == 1 && !copy->dstOffset);
	if (!audit.vertices) {
		assert(!(copy->size % 60));
		audit.vertices = dst;
		audit.meshes   = copy->size / 60;
	} else {
		assert(copy->size == 6 * audit.meshes);
		audit.indices = dst;
	}
}

static void audit_draw(uint32_t rank, uint32_t first, int32_t base)
{
	if (!audit.enabled)
		return;
	unsigned mesh = audit.material_order ? (rank % 100) * 10 + rank / 100 : rank;
	assert(mesh < audit.meshes);
	assert(first == (audit.first ? 3 * mesh : 0));
	assert(base == (audit.base ? (int32_t)(3 * mesh) : 0));
	assert(audit.vertex + 20 * base == 60 * mesh && audit.index + 2 * first == 6 * mesh);
	++audit.checks[recordings];
}

static void VKAPI_CALL update_sets(VkDevice dev, uint32_t count, const VkWriteDescriptorSet *writes,
uint32_t copies, const VkCopyDescriptorSet *src)
{
	if (audit.direct && active && rendered[recordings]) {
		assert(!copies);
		for (unsigned i = 0; i < count; i++) {
			const VkWriteDescriptorSet *w = writes + i;
			assert(w->descriptorCount == 1);
			switch (w->descriptorType) {
			case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
				assert(!w->pBufferInfo->offset && w->pBufferInfo->range == VK_WHOLE_SIZE);
				++audit.writes[recordings];
				break;
			case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
				assert(!w->pBufferInfo->offset && w->pBufferInfo->range == 4096);
				++audit.uniforms[recordings];
				break;
			case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
				++audit.images[recordings];
				break;
			default:
				assert(false);
			}
		}
	}
	DEVICE_FN(UpdateDescriptorSets)
	(dev, count, writes, copies, src);
}

static void VKAPI_CALL push_constants(VkCommandBuffer cmd, VkPipelineLayout layout, VkShaderStageFlags stages,
uint32_t offset, uint32_t size, const void *values)
{
	if (audit.enabled) {
		assert(audit.push && !offset && size == 4 && stages == VK_SHADER_STAGE_VERTEX_BIT);
		++audit.pushes[recordings];
	}
	DEVICE_FN(CmdPushConstants)
	(cmd, layout, stages, offset, size, values);
}
