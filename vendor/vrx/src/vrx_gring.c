#include "vrx/vrx_gring.h"

void vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint16_t gpu_buffer_handle, void *mapped_base_ptr, uint32_t total_buffer_bytes)
{
	ring->gpu_buffer_handle = gpu_buffer_handle;
	ring->mapped_base       = (uint8_t *)mapped_base_ptr;
	ring->slice_size        = total_buffer_bytes / MAX_FRAMES_IN_FLIGHT;
	ring->frame_index       = 0;
	atomic_init(&ring->head, 0);
}

void vrx_gring_begin(vrx_gring_allocator_t *ring, uint64_t absolute_frame_num)
{
	ring->frame_index = (uint32_t)(absolute_frame_num % MAX_FRAMES_IN_FLIGHT);
	atomic_store_explicit(&ring->head, 0, memory_order_relaxed);
}

vrx_gring_slice_t vrx_gring_alloc(vrx_gring_allocator_t *ring, uint32_t bytes, uint32_t alignment)
{
	assert((alignment & (alignment - 1)) == 0 && "Alignment must be a power of 2");

	uint32_t current, aligned, next;
	do {
		current = atomic_load_explicit(&ring->head, memory_order_relaxed);
		aligned = (current + alignment - 1) & ~(alignment - 1);
		next    = aligned + bytes;
		assert(next <= ring->slice_size && "GpuRingAllocator out of memory for this frame!");
	} while (!atomic_compare_exchange_weak_explicit(&ring->head, &current, next, memory_order_relaxed, memory_order_relaxed));

	uint32_t global_offset = (ring->frame_index * ring->slice_size) + aligned;

	return (vrx_gring_slice_t){
	.buffer_handle = ring->gpu_buffer_handle,
	.byte_offset   = global_offset,
	.cpu_ptr       = ring->mapped_base + global_offset,
	};
}

void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size)
{
	*out_offset = ring->frame_index * ring->slice_size;
	*out_size   = atomic_load_explicit(&ring->head, memory_order_acquire);
}
