#include "internal.h"
#include <string.h>

static bool offscreen(const vrx_backend_state_t *base)
{
	return !base->caps.presentation;
}

static bool commands(vkx_t *s, vkx_slot_t *slot)
{
	VkCommandPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = s->context.gpu.family};
	if (!VKX(vkCreateCommandPool(s->device, &pool, NULL, &slot->pool)))
		return false;
	VkCommandBufferAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = slot->pool, .commandBufferCount = 1};
	VkFenceCreateInfo           fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
	return VKX(vkAllocateCommandBuffers(s->device, &alloc, &slot->cmd)) && VKX(vkCreateFence(s->device, &fence, NULL, &slot->fence));
}

vkx_placement_t vkx_storage_placement(vkx_route_t route, bool cpu_reads)
{
	/* Bulk repacking reads cached staging after validation. The record
	 * stream always has a submission-time reader. */
	if (route == VKX_COPY_LOCAL || route == VKX_COPY_DIRECT)
		return (vkx_placement_t){route, route};
	return (vkx_placement_t){cpu_reads ? VKX_STAGING : route, VKX_STAGING};
}

static bool local_staging(vkx_route_t route)
{
	return route == VKX_LOCAL || route == VKX_COPY_LOCAL;
}

/* All producer and record addresses are relative to the storage partition.
 * Bulk copies leave writers on the regular mapping through validation. */
static uint8_t *writer(vkx_route_t route, vkx_slot_t *slot, vkx_buffer_t *dst, uint32_t offset, uint32_t start)
{
	if (route == VKX_LOCAL)
		return (uint8_t *)slot->local.mapped + start;
	if (route == VKX_DIRECT)
		return (uint8_t *)dst->mapped + offset;
	return NULL;
}

static bool create_slots(vrx_backend_t *b)
{
	vkx_t             *s    = (vkx_t *)b->state;
	vrx_upload_plan_t *plan = b->ring.uploads;
	vkx_placement_t    p    = s->placement;
	if ((p.producers || p.records) && !plan->partitioned)
		return SDL_SetError("Vulkan storage placement requires mirrored source partitions");
	vkx_buffer_t *dst      = vrx_registry_frame(b->resources, VRX_FRAME_STORAGE);
	uint32_t      bytes    = plan->limits.staging_bytes;
	uint32_t      capacity = plan->limits.storage_bytes;
	if (local_staging(p.producers) || local_staging(p.records)) {
		s->extra_staging_bytes = (uint64_t)bytes * VRX_FRAMES_IN_FLIGHT;
		if (s->extra_staging_bytes > s->extra_staging_budget)
			return SDL_SetError("Vulkan local staging exceeds additional staging budget");
	}
	if (!commands(s, &s->setup))
		return false;
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		vkx_slot_t *slot = &s->slots[i];
		if (!commands(s, slot) || !vkx_buffer(s, &slot->staging, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VKX_HOST))
			return false;
		if (s->extra_staging_bytes &&
		    !vkx_buffer(s, &slot->local, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VKX_MAPPED_LOCAL))
			return false;
		plan->storage[i] = (vrx_storage_maps_t){
		writer(p.producers, slot, dst, i * capacity, plan->source_base[VRX_FRAME_STORAGE]),
		writer(p.records, slot, dst, i * capacity, plan->source_base[VRX_FRAME_STORAGE])};
	}
	return true;
}

static void *map(vrx_backend_state_t *base, uint32_t slot)
{
	return ((vkx_t *)base)->slots[slot].staging.mapped;
}

static void unmap(vrx_backend_state_t *base, uint32_t slot)
{
	/* Host-coherent mappings stay resident. The shared lifecycle revokes access. */
	(void)base;
	(void)slot;
}

static bool wait_slot(vrx_backend_state_t *base, uint32_t slot)
{
	vkx_t *s = (vkx_t *)base;
	return VKX(vkWaitForFences(s->device, 1, &s->slots[slot].fence, VK_TRUE, UINT64_MAX));
}

static bool begin(vkx_t *s, vkx_slot_t *slot)
{
	VkCommandBufferBeginInfo info = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
	return VKX(vkResetCommandPool(s->device, slot->pool, 0)) && VKX(vkResetFences(s->device, 1, &slot->fence)) &&
	       VKX(vkBeginCommandBuffer(slot->cmd, &info));
}

static vrx_initial_upload_t initialize(vrx_backend_state_t *base, void *native, const void *data, uint32_t bytes)
{
	vkx_t        *s    = (vkx_t *)base;
	vkx_slot_t   *slot = &s->setup;
	vkx_buffer_t *dst  = native;
	uint32_t      size = vrx_transfer_bytes(bytes);
	if (!begin(s, slot) || !vkx_buffer(s, &slot->staging, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VKX_HOST))
		return VRX_UPLOAD_FAILED;
	memcpy(slot->staging.mapped, data, bytes);
	memset((uint8_t *)slot->staging.mapped + bytes, 0, size - bytes);
	vkCmdCopyBuffer(slot->cmd, slot->staging.handle, dst->handle, 1, &(VkBufferCopy){.size = size});
	vkx_transfer_barrier(slot->cmd);
	if (!VKX(vkEndCommandBuffer(slot->cmd))) {
		vkx_free(s, &slot->staging);
		return VRX_UPLOAD_FAILED;
	}
	VkSubmitInfo info = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &slot->cmd};
	if (!VKX(vkQueueSubmit(s->queue, 1, &info, slot->fence)) ||
	    !VKX(vkWaitForFences(s->device, 1, &slot->fence, VK_TRUE, UINT64_MAX)))
		return VRX_UPLOAD_PENDING;
	vkx_free(s, &slot->staging);
	return VRX_UPLOAD_COMPLETE;
}

static vrx_submission_t submit(const vrx_backend_t *b, const vrx_validated_frame_t *frame)
{
	vkx_t      *s    = (vkx_t *)b->state;
	vkx_slot_t *slot = &s->slots[frame->slot];
	if (!begin(s, slot) || ((frame->renders || frame->dispatches) && !vkx_prepare(s, slot, frame)))
		return VRX_NOT_SUBMITTED;
	vkx_image_t          targets[VRX_MAX_WINDOW_TARGETS] = {0};
	uint32_t             indices[VRX_MAX_WINDOW_TARGETS];
	VkPipelineStageFlags stages[VRX_MAX_WINDOW_TARGETS];
	VkSemaphore          signals[VRX_MAX_WINDOW_TARGETS];
	bool                 ok = true, execute = !frame->targets;
	for (unsigned i = 0; frame->targets >> i; ++i) {
		if (!(frame->targets & (1u << i)))
			continue;
		if (!vkx_acquire(s, s->windows + i, frame->slot, indices + i, targets + i)) {
			ok = false;
			continue;
		}
		execute |= targets[i].image != VK_NULL_HANDLE;
		if (targets[i].rendered) {
			uint32_t n = s->unconsumed_count - 1;
			stages[n]  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
			signals[n] = targets[i].rendered;
		}
	}
	if (!ok && !execute)
		return VRX_NOT_SUBMITTED;
	if ((execute && !vkx_replay(b, frame, targets)) || !VKX(vkEndCommandBuffer(slot->cmd)))
		return s->unconsumed_count ? VRX_EMPTY_UNFENCED : VRX_NOT_SUBMITTED;
	VkSubmitInfo info = {
	.sType                = VK_STRUCTURE_TYPE_SUBMIT_INFO,
	.commandBufferCount   = 1,
	.pCommandBuffers      = &slot->cmd,
	.waitSemaphoreCount   = s->unconsumed_count,
	.pWaitSemaphores      = s->unconsumed,
	.pWaitDstStageMask    = stages,
	.signalSemaphoreCount = s->unconsumed_count,
	.pSignalSemaphores    = signals};
	if (!VKX(vkQueueSubmit(s->queue, 1, &info, slot->fence)))
		return execute ? VRX_UNFENCED : VRX_EMPTY_UNFENCED;
	s->unconsumed_count = 0;
	if (!execute)
		return VRX_SKIPPED;
	for (unsigned i = 0; frame->targets >> i; ++i)
		if (targets[i].rendered && !vkx_present(s, s->windows + i, indices[i]))
			ok = false;
	return ok ? VRX_SUBMITTED : VRX_PARTIAL;
}

const vrx_backend_ops_t vkx_ops = {
.error            = SDL_SetError,
.offscreen        = offscreen,
.create_slots     = create_slots,
.map              = map,
.unmap            = unmap,
.submit           = submit,
.wait             = wait_slot,
.idle             = vkx_idle,
.release_window   = vkx_release_window,
.initialize       = initialize,
.create_compute   = vkx_create_compute,
.destroy_compute  = vkx_destroy_compute,
.destroy_pipeline = vkx_destroy_pipeline,
.destroy_material = vkx_destroy_material,
.close            = vkx_close};
