#include "vrx/vrx_gring.h"
#include "resources/registry.h"

bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint32_t bytes_per_frame)
{
	if (!ring || !bytes_per_frame || bytes_per_frame % 256 || bytes_per_frame > UINT32_MAX / VRX_FRAMES_IN_FLIGHT) {
		return false;
	}
	ring->mapped_base       = NULL;
	ring->slice_size        = bytes_per_frame;
	ring->frame_index       = 0;
	ring->generation        = 0;
	atomic_init(&ring->head, 0);
	atomic_init(&ring->usage, 0);
	return true;
}

bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base)
{
	if (!ring || !ring->slice_size || frame_index >= VRX_FRAMES_IN_FLIGHT || !mapped_base)
		return false;
	uint64_t generation = vrx_next_generation();
	if (!generation)
		return false;
	ring->frame_index = frame_index;
	ring->generation = generation;
	ring->mapped_base = mapped_base;
	atomic_store_explicit(&ring->head, 0, memory_order_relaxed);
	atomic_store_explicit(&ring->usage, 0, memory_order_relaxed);
	return true;
}

bool vrx_gring_alloc(vrx_gring_allocator_t *ring, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice)
{
	if (!ring || !ring->mapped_base || !slice || !bytes || !alignment ||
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
	/* Each request consumes at least one byte. Both sums are bounded by
	 * slice_size, so the byte sum cannot carry into the request count. */
	atomic_fetch_add_explicit(&ring->usage, (UINT64_C(1) << 32) + bytes, memory_order_relaxed);
	*slice = (vrx_gring_slice_t){
	.byte_offset   = ring->frame_index * ring->slice_size + aligned,
	.byte_size     = bytes,
	.generation    = ring->generation,
	.cpu_ptr       = ring->mapped_base + aligned,
	};
	return true;
}

vrx_buffer_slice_t vrx_gring_buffer(vrx_gring_slice_t slice, vrx_dynamic_buffer_t role)
{
	if (!slice.generation || (unsigned)role >= VRX_DYNAMIC_BUFFER_COUNT)
		return (vrx_buffer_slice_t){0};
	return (vrx_buffer_slice_t){vrx_frame_buffer(slice.generation, role), slice.byte_offset, slice.byte_size};
}

void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size)
{
	*out_offset = ring->frame_index * ring->slice_size;
	*out_size   = atomic_load_explicit(&ring->head, memory_order_relaxed);
}

void vrx_gring_get_usage(const vrx_gring_allocator_t *ring, uint32_t *requests, uint64_t *useful_bytes)
{
	uint64_t usage = atomic_load_explicit(&ring->usage, memory_order_relaxed);
	*requests = (uint32_t)(usage >> 32);
	*useful_bytes = (uint32_t)usage;
}
