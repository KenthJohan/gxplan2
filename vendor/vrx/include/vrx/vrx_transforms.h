#pragma once

/** @file
 *  @brief Frame-local matrix allocation and allocation-coverage validation.
 */

#include "vrx/vrx_gring.h"

/** @brief Storage size of one transform matrix: sixteen floats. */
enum { VRX_TRANSFORM_BYTES = sizeof(float[16]) };

/** @brief Matrix allocation registry layered on a staging allocator. */
typedef struct {
	vrx_gring_allocator_t *ring; /**< Caller-owned shared allocator. */
	uint8_t               *allocated; /**< One coverage byte per frame matrix slot. */
	uint32_t               capacity;  /**< Matrix slots per frame. */
} vrx_transforms_t;

/** @brief Initialize a transform registry and its coverage map.
 *
 *  @param[out] transforms Registry to initialize.
 *  @param[in] ring Initialized allocator whose capacity is divisible by
 *  @c VRX_TRANSFORM_BYTES. The registry does not own the ring.
 *  @return true on success, false for invalid state or allocation failure.
 *  @note Not a hot path. Coverage memory is allocated once and reused.
 */
bool vrx_transforms_init(vrx_transforms_t *transforms, vrx_gring_allocator_t *ring);

/** @brief Release transform coverage storage and zero the registry.
 *  @param[in,out] transforms Registry to release.
 *  @note Not a hot path. Do not call while allocations or validation are active.
 */
void vrx_transforms_fini(vrx_transforms_t *transforms);

/** @brief Begin a frame and clear transform allocation coverage.
 *
 *  This calls @ref vrx_gring_begin; do not reset the ring separately.
 *  Start only after all users of the prior frame and selected slot have
 *  completed, and never race this operation with allocation or validation.
 *
 *  @param[in,out] transforms Initialized registry.
 *  @param[in] frame_index Slot in `[0, VRX_FRAMES_IN_FLIGHT)`.
 *  @param[in] mapped_base Aligned mapped CPU storage for this slot.
 *  @return true on success, false for invalid state or arguments.
 *  @note Frame-boundary hot path. Clearing the coverage map is O(matrix
 *  capacity) and contains no heap allocation.
 */
bool vrx_transforms_begin(vrx_transforms_t *transforms, uint32_t frame_index, void *mapped_base);

/** @brief Atomically reserve consecutive, 64-byte-aligned matrix slots.
 *
 *  Concurrent allocations are supported because each reservation owns a
 *  disjoint range. The caller must initialize every matrix before it joins and
 *  before compile-time validation or GPU upload.
 *
 *  @param[in,out] transforms Active registry.
 *  @param[in] count Number of contiguous matrices to reserve.
 *  @param[out] slice Reserved staging range.
 *  @return true on success, false for invalid state or exhausted capacity.
 *  @note Hot path for transform producers. Keep this bounded to atomic ring
 *  reservation plus $O(count)$ coverage marking; it does not allocate heap
 *  memory.
 */
bool vrx_transforms_alloc(vrx_transforms_t *transforms, uint32_t count, vrx_gring_slice_t *slice);

/** @brief Test whether a contiguous matrix-index range was allocated this frame.
 *
 *  This checks allocation coverage only. It cannot detect uninitialized,
 *  partially initialized, or numerically invalid matrix data.
 *
 *  @param[in] transforms Active registry.
 *  @param[in] first_index Absolute transform index, including frame offset.
 *  @param[in] count Number of contiguous slots to validate.
 *  @return true only when every requested slot was allocated in this frame.
 *  @note Compile-boundary hot helper. Cost is $O(count)$; call after producers
 *  join and avoid adding it to the producer loop when possible.
 */
bool vrx_transforms_valid(const vrx_transforms_t *transforms, uint32_t first_index, uint32_t count);
