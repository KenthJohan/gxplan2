#pragma once

/** @file
 *  @brief Concurrent frame allocation with a fenced staging source and separate GPU destinations.
 */

#include "vrx/vrx_buffer.h"
#include <stddef.h>

/** @brief Number of independently fenced frame slots. */
#define VRX_FRAMES_IN_FLIGHT 3

/** @brief Meaning of a producer array, independent of GPU usage bits. */
typedef enum {
	VRX_ALLOC_VERTEX,  /**< Vertex input. */
	VRX_ALLOC_INDEX,   /**< Index input. */
	VRX_ALLOC_STORAGE, /**< General storage. */
	VRX_ALLOC_INSTANCE /**< Shader instance data in frame storage. */
} vrx_allocation_kind_t;

/** @brief Array layout shared by producers and indexed pipelines. */
typedef struct {
	uint32_t id;        /**< Application identity, nonzero only for instance data. */
	uint32_t stride;    /**< Useful bytes per record, including internal padding. */
	uint32_t alignment; /**< Array alignment in bytes, power of two through 256. */
} vrx_layout_t;

/** @brief One contiguous array, one original upload request. */
typedef struct {
	vrx_allocation_kind_t kind;   /**< Logical purpose of this reservation. */
	uint32_t              count;  /**< Positive number of records. */
	vrx_layout_t          layout; /**< Instance stride must preserve alignment. */
} vrx_allocation_t;

/** @brief Capacities per frame slot, including alignment and transfer padding. */
typedef struct {
	uint32_t staging_bytes; /**< Mapped source capacity. Partitions mirror GPU arenas when their sum fits. */
	uint32_t vertex_bytes;  /**< Vertex partition capacity. */
	uint32_t index_bytes;   /**< Index partition capacity. */
	uint32_t storage_bytes; /**< Graphics storage partition capacity. */
	uint32_t max_uploads;   /**< Reservation limit including generated instance tables. */
} vrx_frame_limits_t;

/** @brief Write destination.byte_size bytes at cpu_ptr before joining. */
typedef struct {
	void              *cpu_ptr;        /**< Mapped source span, valid until unmap. */
	vrx_buffer_slice_t destination;    /**< Frame-generation GPU slice excluding padding. */
	uint32_t           request;        /**< Original reservation index. Add the element index for a block. */
	uint32_t           instance_owner; /**< One-based instance reservation, zero for other kinds. Add the block element index. */
} vrx_gring_slice_t;

/** @brief Equally spaced, individually tracked reservations. */
typedef struct {
	vrx_gring_slice_t first;  /**< First element, excluding padding. */
	uint32_t          stride; /**< Byte step in both source and destination. */
} vrx_gring_block_t;

/** @brief Private frame reservation and copy metadata. */
typedef struct vrx_upload_plan vrx_upload_plan_t;

/** @brief Frame allocator. Treat all fields as read-only outside VRX. */
typedef struct {
	uint8_t           *mapped_base; /**< Borrowed staging mapping, active frame only. */
	uint32_t           frame_index; /**< Current fenced slot. */
	uint64_t           generation;  /**< Identity shared by the staging source and destination slices. */
	vrx_upload_plan_t *uploads;     /**< Owned reusable reservation storage. */
} vrx_gring_allocator_t;

/** @brief Allocate reusable frame metadata at setup.
 *  @param[out] ring Allocator to initialize.
 *  @param[in] limits Positive request limit and nonzero byte capacities divisible by 256.
 *  Each GPU capacity times VRX_FRAMES_IN_FLIGHT must fit in uint32_t.
 *  @return False on invalid limits or allocation failure.
 */
bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, const vrx_frame_limits_t *limits);

/** @brief Release frame metadata after all producers and consumers finish.
 *  @param[in,out] ring Initialized allocator. The mapping remains caller-owned.
 */
void vrx_gring_allocator_fini(vrx_gring_allocator_t *ring);

/** @brief Reset the allocation plan after joining workers and waiting for slot reuse.
 *  @param[in,out] ring Initialized allocator.
 *  @param[in] frame_index Reusable slot below VRX_FRAMES_IN_FLIGHT.
 *  @param[in] mapped_base Borrowed staging mapping for the slot.
 *  @return False for invalid arguments or exhausted generations.
 */
bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base);

/** @brief Atomically reserve a CPU span, GPU slice and ordered upload request.
 *  @param[in,out] ring Active, unfrozen allocator.
 *  @param[in] array One array. Both spans use at least four-byte alignment.
 *  @param[out] slice Writable span and destination on success.
 *  @return False on invalid input or exhaustion without consuming capacity.
 *  @note Hot path. Concurrent reservations require no heap allocation. Join all
 *  writers before consuming their data. Compilation seals producer allocation.
 */
bool vrx_gring_alloc(vrx_gring_allocator_t *ring, const vrx_allocation_t *array, vrx_gring_slice_t *slice);

/** @brief Reserve a block of equal slices atomically.
 *  @param[in,out] ring Active, unfrozen allocator.
 *  @param[in] count Number of independent requests.
 *  @param[in] array One array per request.
 *  @param[out] block First slice and byte stride, valid only on success.
 *  @return False without consuming any capacity on invalid input or exhaustion.
 *  @note Hot path. Element i starts at first plus i times stride in both
 *  address spaces. Initialize every element and join all writers before compiling.
 */
bool vrx_gring_alloc_block(vrx_gring_allocator_t *ring, uint32_t count, const vrx_allocation_t *array, vrx_gring_block_t *block);

/** @brief Read successful reservation counts and sizes after producers join.
 *  @param[in] ring Active allocator.
 *  @param[out] requests Allocation count including compiler allocations.
 *  @param[out] useful_bytes Requested byte sum without gaps or padding.
 */
void vrx_gring_get_usage(const vrx_gring_allocator_t *ring, uint32_t *requests, uint64_t *useful_bytes);
