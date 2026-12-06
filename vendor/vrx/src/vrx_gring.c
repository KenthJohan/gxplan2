#include "vrx/vrx_gring.h"

bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint16_t gpu_buffer_handle, uint32_t bytes_per_frame)
{
	if (!ring || gpu_buffer_handle > UINT16_MAX - (VRX_GRING_HANDLE_COUNT - 1) ||
	    !bytes_per_frame || bytes_per_frame % 256 || bytes_per_frame > UINT32_MAX / VRX_FRAMES_IN_FLIGHT) {
		return false;
	}
	ring->gpu_buffer_handle = gpu_buffer_handle;
	ring->mapped_base       = NULL;
	ring->slice_size        = bytes_per_frame;
	ring->frame_index       = 0;
	atomic_init(&ring->head, 0);
	atomic_init(&ring->transform_head, 0);
	return true;
}

bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base)
{
	if (!ring || !ring->slice_size || frame_index >= VRX_FRAMES_IN_FLIGHT || !mapped_base)
		return false;
	ring->frame_index = frame_index;
	ring->mapped_base = mapped_base;
	atomic_store_explicit(&ring->head, 0, memory_order_relaxed);
	atomic_store_explicit(&ring->transform_head, 0, memory_order_relaxed);
	return true;
}

bool vrx_gring_alloc(vrx_gring_allocator_t *ring, vrx_gring_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice)
{
	if (!ring || !ring->mapped_base || !slice || !bytes || !alignment ||
	    usage < VRX_GRING_VERTEX || usage >= VRX_GRING_USAGE_COUNT ||
	    alignment > 256 || (alignment & (alignment - 1)) ||
	    ((uintptr_t)ring->mapped_base & (alignment - 1))) {
		return false;
	}
	uint32_t current, aligned, next;
	do {
		current = atomic_load_explicit(&ring->head, memory_order_relaxed);
		if (current > UINT32_MAX - (alignment - 1))
			return false;
		aligned = (current + alignment - 1) & ~(alignment - 1);
		if (aligned > ring->slice_size || bytes > ring->slice_size - aligned)
			return false;
		next = aligned + bytes;
	} while (!atomic_compare_exchange_weak_explicit(&ring->head, &current, next, memory_order_relaxed, memory_order_relaxed));
	if (usage == VRX_GRING_STORAGE) {
		current = atomic_load_explicit(&ring->transform_head, memory_order_relaxed);
		while (current < next &&
		    !atomic_compare_exchange_weak_explicit(&ring->transform_head, &current, next,
		        memory_order_relaxed, memory_order_relaxed)) {
		}
	}

	*slice = (vrx_gring_slice_t){
	.buffer_handle = (uint16_t)(ring->gpu_buffer_handle +
	    (uint16_t)(usage == VRX_GRING_INSTANCE_INDEX ? VRX_GRING_STORAGE : usage)),
	.byte_offset   = ring->frame_index * ring->slice_size + aligned,
	.cpu_ptr       = ring->mapped_base + aligned,
	};
	return true;
}

void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size)
{
	*out_offset = ring->frame_index * ring->slice_size;
	*out_size   = atomic_load_explicit(&ring->head, memory_order_relaxed);
}

void vrx_gring_get_transform_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size)
{
	*out_offset = ring->frame_index * ring->slice_size;
	*out_size   = atomic_load_explicit(&ring->transform_head, memory_order_relaxed);
}
