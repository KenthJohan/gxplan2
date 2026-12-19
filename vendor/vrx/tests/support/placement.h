#pragma once
/* Private extension to the ID fixture. Expose readback usage only in the
 * test binary, and fail one slot wait before the mapping is published. */
#include "../../src/backend/vulkan/internal.h"
#include "../../src/compiler/plan.h"

static vkx_placement_t placement;
static bool            fail_wait, corrupt_generation;
enum { PARTITION = 512 };

extern __typeof__(vkCreateBuffer)       __real_vkCreateBuffer;
extern __typeof__(vkWaitForFences)      __real_vkWaitForFences;
extern __typeof__(vrx_gather_instances) __real_vrx_gather_instances;

VkResult __wrap_vkCreateBuffer(VkDevice device, const VkBufferCreateInfo *info, const VkAllocationCallbacks *allocator, VkBuffer *out)
{
	VkBufferCreateInfo read = *info;
	if (read.usage & VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)
		read.usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	return __real_vkCreateBuffer(device, &read, allocator, out);
}

VkResult __wrap_vkWaitForFences(VkDevice device, uint32_t n, const VkFence *fences, VkBool32 all, uint64_t timeout)
{
	if (fail_wait)
		return VK_TIMEOUT;
	return __real_vkWaitForFences(device, n, fences, all, timeout);
}

bool __wrap_vrx_gather_instances(const vrx_workspace_t *w, const vrx_transforms_t *t, uint32_t first, uint32_t end)
{
	if (!corrupt_generation)
		return __real_vrx_gather_instances(w, t, first, end);
	assert(t->allocated[1]);
	t->allocated[1] = 0;
	bool ok         = __real_vrx_gather_instances(w, t, first, end);
	t->allocated[1] = 1;
	return ok;
}

static vkx_buffer_t *frame_storage(vrx_renderer_t *r)
{
	return vrx_registry_frame(r->backend.resources, VRX_FRAME_STORAGE);
}

static vrx_renderer_t *placement_renderer(vrx_compile_mode_t mode)
{
	vrx_vulkan_desc_t desc = {.context = images.context, .renderer = {.mode = mode, .limits = {1024, 256, 256, PARTITION, 16}}};
	vkx_t            *s    = vkx_open(&desc, true);
	assert(s);
	s->placement      = placement;
	vrx_renderer_t *r = vrx_renderer_open(&s->base, &desc.renderer);
	assert(r);
	test_begin(&images);
	vkCmdFillBuffer(images.cmd, frame_storage(r)->handle, 0, VK_WHOLE_SIZE, 0xabababab);
	test_finish(&images);
	return r;
}

static void marker(vrx_renderer_t *r, uint8_t tag)
{
	vrx_gring_slice_t slice;
	assert(vrx_renderer_alloc(r, VRX_BUFFER_STORAGE, 3, 4, &slice));
	memset(slice.cpu_ptr, tag, 3);
}

static void reject_corruption(vrx_renderer_t *r)
{
	vrx_backend_t              *b      = &r->backend;
	vrx_upload_plan_t          *plan   = b->ring.uploads;
	const vrx_upload_request_t *table  = plan->requests + plan->producers.count;
	vrx_instance_record_t      *record = (void *)vrx_record_address(&b->ring, table->source_offset);
	vrx_instance_record_t       saved  = record[1];
	uint32_t                    base   = b->ring.frame_index * b->transforms.capacity;
	/* Unallocated slot, adjacent partitions, overflow and all three
	 * forbidden words of the index-only layout. */
	vrx_instance_record_t invalid[] = {
	{base, 0, 0, 0}, {base - 1, 0, 0, 0}, {base + b->transforms.capacity, 0, 0, 0}, {UINT32_MAX, 0, 0, 0},
	{base + 1, 1, 0, 0}, {base + 1, 0, 1, 0}, {base + 1, 0, 0, 1}};
	for (unsigned i = 0; i < SDL_arraysize(invalid); i++) {
		record[1] = invalid[i];
		assert(!vrx_renderer_submit(r) && b->ring.mapped_base);
	}
	record[1] = saved;
	/* An upload extending into the untouched alignment gap must fail
	 * even if it would not issue a device command. */
	unsigned mutations = 0;
	for (size_t cursor = 0; cursor < r->commands.head;) {
		uint8_t *bytes = (uint8_t *)r->commands.buffer + cursor;
		uint32_t op;
		memcpy(&op, bytes, sizeof op);
		if (op == VRX_T2OP_UPLOAD_BUFFER) {
			vrx_t2cmd_upload_buffer_t upload;
			memcpy(&upload, bytes, sizeof upload);
			if (upload.destination.buffer.id == plan->buffers[VRX_FRAME_STORAGE].id &&
			    (upload.destination.byte_offset == base * 64 || upload.source_offset == table->source_offset)) {
				vrx_t2cmd_upload_buffer_t bad = upload;
				if (upload.source_offset == table->source_offset)
					bad.destination.byte_size -= 4;
				else
					bad.destination.byte_size += 4;
				memcpy(bytes, &bad, sizeof bad);
				assert(!vrx_renderer_submit(r) && b->ring.mapped_base);
				memcpy(bytes, &upload, sizeof upload);
				mutations++;
			}
		} else if (op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t push;
			memcpy(&push, bytes, sizeof push);
			push.index++;
			memcpy(bytes, &push, sizeof push);
			assert(!vrx_renderer_submit(r) && b->ring.mapped_base);
			push.index--;
			memcpy(bytes, &push, sizeof push);
			mutations++;
		}
		cursor += vrx_t2_op_size(op);
	}
	assert(mutations == 3);
}

static void check_publication(vrx_renderer_t *r, unsigned frame, vrx_compile_mode_t mode)
{
	const vkx_t              *s         = (const vkx_t *)r->backend.state;
	const vkx_upload_stats_t *stats     = &s->slots[frame % VRX_FRAMES_IN_FLIGHT].uploads;
	bool                      ref       = mode == VRX_COMPILE_REFERENCE;
	unsigned                  producers = ref ? 3 : 2;
	unsigned                  tables    = ref ? 2 + frame % 2 : 1;
	unsigned                  direct    = vkx_direct(placement.producers) ? 136 : 0;
	unsigned                  regions   = direct ? producers : 0;
	if (vkx_direct(placement.records)) {
		direct += 64;
		regions += tables;
	}
	assert(stats->direct_bytes == direct && stats->direct_regions == regions);
	unsigned host = 0, copies = 0;
	if (placement.producers == VKX_COPY_LOCAL) {
		host   = 328;
		copies = producers + tables + 2;
	} else if (placement.producers == VKX_COPY_DIRECT) {
		host   = 200;
		copies = producers + tables;
	}
	assert(stats->host_bytes == host && stats->host_regions == copies);
}

static void check_partitions(vrx_renderer_t *r)
{
	/* Replay all producer and generated bytes independently, including
	 * both zero tails, the two alignment gaps and the unused suffix. */
	uint8_t expected[VRX_FRAMES_IN_FLIGHT * PARTITION];
	memset(expected, 0xab, sizeof expected);
	for (unsigned slot = 0; slot < VRX_FRAMES_IN_FLIGHT; slot++) {
		unsigned frame = slot + VRX_FRAMES_IN_FLIGHT;
		uint8_t *dst   = expected + slot * PARTITION;
		memset(dst, frame, 3);
		dst[3]           = 0;
		float models[32] = {[0] = 1, [5] = 1, [16] = 2, [21] = 1};
		memcpy(dst + 64, models, sizeof models);
		memset(dst + 192, frame + 16, 3);
		dst[195]                        = 0;
		unsigned              index     = slot * PARTITION / 64 + 1;
		vrx_instance_record_t records[] = {{index, 0, 0, 0}, {index + 1, 0, 0, 0},
		{index, frame % 2 ? 42 : 41, 0, 0}, {index + 1, frame % 2 ? 43 : 41, frame % 2 ? 0 : 1, 0}};
		memcpy(dst + 208, records, sizeof records);
	}
	test_begin(&images);
	VkMemoryBarrier read = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
	vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &read, 0, NULL, 0, NULL);
	vkCmdCopyBuffer(images.cmd, frame_storage(r)->handle, images.download, 1, &(VkBufferCopy){.size = sizeof expected});
	VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
	test_finish(&images);
	void    *data;
	VkDevice d = images.context.gpu.device;
	assert(vkMapMemory(d, images.memory, 0, VK_WHOLE_SIZE, 0, &data) == VK_SUCCESS);
	assert(!memcmp(expected, data, sizeof expected));
	vkUnmapMemory(d, images.memory);
}
