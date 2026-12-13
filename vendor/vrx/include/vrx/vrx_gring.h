#pragma once

/** @file
 *  @brief Concurrent frame-local allocation into mapped GPU staging storage.
 *
 *  The ring metadata does not own the mapped memory. A backend supplies one
 *  mapped transfer buffer per frame and uses the returned destination offsets
 *  for upload.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdbool.h>

/** @brief Number of frame slots used by the VRX SDL GPU backend. */
#define VRX_FRAMES_IN_FLIGHT 3

/** @brief A reserved byte range in the current mapped frame. */
typedef struct {
	/** Byte offset in the destination buffer, including frame-slot partitioning. */
	uint32_t byte_offset;
	/** Writable pointer into the current frame's mapped transfer buffer. */
	void    *cpu_ptr;
} vrx_gring_slice_t;

/** @brief Frame-local concurrent bump allocator over externally owned storage. */
typedef struct {
	uint8_t    *mapped_base; /**< Current mapped transfer buffer base. */
	uint32_t    slice_size;  /**< Capacity in bytes for each frame slot. */
	uint32_t    frame_index; /**< Active destination slot. */
	uint64_t    generation;  /**< Identity of the active frame. */
	atomic_uint head;        /**< Atomic next byte in the active slot. */
	atomic_uint_fast64_t usage; /**< Packed allocation count and useful bytes. */
} vrx_gring_allocator_t;

/** @brief Initialize ring metadata without allocating staging storage.
 *
 *  @param[out] ring Allocator metadata to initialize.
 *  @param[in] bytes_per_frame Per-slot capacity. It must be nonzero, a multiple
 *  of 256, and small enough for all @ref VRX_FRAMES_IN_FLIGHT slots.
 *  @return true on success, false for an invalid object or capacity.
 *  @note Not a hot path. Initialize once; the SDL backend supplies the mapped
 *  storage at each @ref vrx_gring_begin.
 */
bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, uint32_t bytes_per_frame);

/** @brief Select a reusable frame slot and reset its allocation head.
 *
 *  Call only after every user of this slot's prior frame has completed. No
 *  allocation, range read, or write may race with begin.
 *
 *  @param[in,out] ring Initialized allocator.
 *  @param[in] frame_index Slot in `[0, VRX_FRAMES_IN_FLIGHT)`.
 *  @param[in] mapped_base Valid aligned base of the slot's mapped CPU storage.
 *  @return true on success, false for invalid state or arguments.
 *  @note Frame-boundary operation. Fence waiting belongs to this lifecycle
 *  phase, not the producer allocation loop.
 */
bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base);

/** @brief Atomically reserve aligned bytes from the active frame.
 *
 *  Concurrent callers are supported. The returned range is unique, but the
 *  allocator provides no publication barrier: writers must finish their
 *  non-atomic payload writes before the consumer validates or uploads them.
 *  @p alignment must be a power of two no greater than 256, and the mapped base
 *  must satisfy it.
 *
 *  @param[in,out] ring Active allocator.
 *  @param[in] bytes Positive byte count to reserve.
 *  @param[in] alignment Required power-of-two alignment.
 *  @param[out] slice Destination slice on success.
 *  @return true on success, false if invalid or if the frame is exhausted.
 *  @note Hot path for geometry and storage producers. It uses bounded atomic
 *  compare/exchange work and does not allocate; avoid per-allocation validation
 *  or synchronization wrappers here.
 */
bool vrx_gring_alloc(vrx_gring_allocator_t *ring, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice);

/** @brief Report the destination range covering this frame's allocations.
 *
 *  The range starts at the frame partition and includes alignment padding.
 *  Call after all producers have joined; otherwise the observed end is only a
 *  snapshot of the atomic head and may grow immediately.
 *
 *  @param[in] ring Active allocator.
 *  @param[out] out_offset Start byte in the destination buffer.
 *  @param[out] out_size Number of used bytes in the current frame partition.
 *  @note Frame-boundary hot path. Constant time and allocation-free.
 */
void vrx_gring_get_dirty_range(const vrx_gring_allocator_t *ring, uint32_t *out_offset, uint32_t *out_size);

/** @brief Read successful reservation counts and sizes after producers join.
 *  @param[in] ring Active allocator.
 *  @param[out] requests Allocation count including compiler allocations.
 *  @param[out] useful_bytes Sum of requested sizes without gaps.
 *  @note Frame boundary. Both counters reset at frame begin.
 */
void vrx_gring_get_usage(const vrx_gring_allocator_t *ring, uint32_t *requests, uint64_t *useful_bytes);
