#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <assert.h>

#define MAX_FRAMES_IN_FLIGHT 3

typedef struct {
	uint16_t buffer_handle; // Handle to the single giant GPU vertex/index/storage buffer
	uint32_t byte_offset;   // Byte offset to pass to vkCmdBindVertexBuffers / SDL_GPUBufferBinding
	void    *cpu_ptr;       // Mapped pointer where the caller writes vertex/instance data
} vrx_gring_slice_t;

typedef struct {
	uint16_t    gpu_buffer_handle; // Handle to the backing GPU buffer
	uint8_t    *mapped_base;       // Persistently mapped CPU pointer (or TransferBuffer ptr)
	uint32_t    slice_size;        // Bytes available per frame (total_size / MAX_FRAMES_IN_FLIGHT)
	uint32_t    frame_index;       // Current frame modulo MAX_FRAMES_IN_FLIGHT
	atomic_uint head;              // Lock-free atomic bump offset within current frame slice
} vrx_gring_allocator_t;

void vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint16_t gpu_buffer_handle, void *mapped_base_ptr, uint32_t total_buffer_bytes);

// Called once per engine tick (not per window). It advances frame_index = frame_num % MAX_FRAMES_IN_FLIGHT
void vrx_gring_begin(vrx_gring_allocator_t *ring, uint64_t absolute_frame_num);

// Thread-safe, lock-free bump allocation (can be called concurrently from any worker thread!)
// `alignment` should be 16 for vertex/instance buffers, or minUniformBufferOffsetAlignment (e.g. 256) for UBOs
vrx_gring_slice_t vrx_gring_alloc(vrx_gring_allocator_t *ring, uint32_t bytes, uint32_t alignment);

// Helper for SDL_GPU: Returns the exact dirty byte range written this frame so Tier 2 can upload it in 1 call
void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size);
