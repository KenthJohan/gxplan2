#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdbool.h>

#define VRX_FRAMES_IN_FLIGHT 3

typedef enum {
	VRX_GRING_VERTEX,
	VRX_GRING_INDEX,
	VRX_GRING_STORAGE,
	VRX_GRING_INSTANCE_INDEX, // Reserved for compiler-generated instance lookup data
	VRX_GRING_USAGE_COUNT
} vrx_gring_usage_t;

enum { VRX_GRING_HANDLE_COUNT = 3 };

typedef struct {
	uint16_t buffer_handle;
	uint32_t byte_offset;
	void    *cpu_ptr;
} vrx_gring_slice_t;

typedef struct {
	uint16_t    gpu_buffer_handle; // First of three consecutive vertex, index, and storage handles
	uint8_t    *mapped_base;       // Start of the mapped current-frame transfer buffer
	uint32_t    slice_size;
	uint32_t    frame_index;
	atomic_uint head; // Lock-free atomic bump offset within current frame slice
	atomic_uint transform_head;
} vrx_gring_allocator_t;

bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint16_t gpu_buffer_handle, uint32_t bytes_per_frame);

// Called only after the previous users of this slot have completed.
bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base);

// Thread-safe allocations; all writers must finish before the frame is executed.
bool vrx_gring_alloc(vrx_gring_allocator_t *ring, vrx_gring_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice);

// Returns the range containing this frame's allocations, including alignment padding.
void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size);
void vrx_gring_get_transform_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size);
