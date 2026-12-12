#include "vrx/vrx_gring.h"

static atomic_uint_fast64_t next_frame_generation = 1;

bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint32_t bytes_per_frame)
{
	if (!ring || !bytes_per_frame || bytes_per_frame % 256) {
		return false;
	}
	ring->mapped_base       = NULL;
	ring->slice_size        = bytes_per_frame;
	ring->frame_index       = 0;
	ring->generation        = 0;
	atomic_init(&ring->head, 0);
	return true;
}

bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base)
{
	if (!ring || !ring->slice_size || frame_index >= VRX_FRAMES_IN_FLIGHT || !mapped_base)
		return false;
	uint_fast64_t generation = atomic_load_explicit(&next_frame_generation, memory_order_relaxed);
	do {
		if (generation == UINT64_MAX)
			return false;
	} while (!atomic_compare_exchange_weak_explicit(&next_frame_generation, &generation, generation + 1,
	    memory_order_relaxed, memory_order_relaxed));
	ring->frame_index = frame_index;
	ring->generation = generation;
	ring->mapped_base = mapped_base;
	atomic_store_explicit(&ring->head, 0, memory_order_relaxed);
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
	*slice = (vrx_gring_slice_t){
	.byte_offset   = aligned,
	.cpu_ptr       = ring->mapped_base + aligned,
	};
	return true;
}

void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size)
{
	*out_offset = 0;
	*out_size   = atomic_load_explicit(&ring->head, memory_order_relaxed);
}
