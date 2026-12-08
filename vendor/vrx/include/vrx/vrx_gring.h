#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdbool.h>

#define VRX_FRAMES_IN_FLIGHT 3

typedef struct {
	uint32_t byte_offset; // Offset in the frame-partitioned destination buffer
	void    *cpu_ptr;     // Address in the current frame's mapped upload buffer
} vrx_gring_slice_t;

typedef struct {
	uint8_t    *mapped_base;       // Start of the mapped current-frame transfer buffer
	uint32_t    slice_size;
	uint32_t    frame_index;
	atomic_uint head; // Lock-free atomic bump offset within current frame slice
} vrx_gring_allocator_t;

bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint32_t bytes_per_frame);

// Called only after the previous users of this slot have completed.
bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base);

// Thread-safe byte allocations; callers choose the destination buffer.
// All writers must finish before the frame is executed.
bool vrx_gring_alloc(vrx_gring_allocator_t *ring, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice);

// Returns the range containing this frame's allocations, including alignment padding.
void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size);
