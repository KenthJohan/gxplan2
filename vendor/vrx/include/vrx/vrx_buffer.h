#pragma once

/** @file
 *  @brief Portable buffer contracts and registry operations.
 */
#include <stdbool.h>
#include "vrx/vrx_resource.h"

/** @brief Buffer memory class. */
typedef enum {
	VRX_MEMORY_GPU,      /**< Device-local draw or shader data. */
	VRX_MEMORY_UPLOAD,   /**< CPU-to-GPU transfer source. */
	VRX_MEMORY_READBACK, /**< GPU-to-CPU transfer destination. */
} vrx_memory_class_t;

/** @brief Supported buffer roles. Select one graphics role at most. Compute and indirect may combine with it. */
typedef enum {
	VRX_BUFFER_VERTEX   = 1u << 0, /**< Vertex input. */
	VRX_BUFFER_INDEX    = 1u << 1, /**< Index input. */
	VRX_BUFFER_STORAGE  = 1u << 2, /**< Read-only graphics storage. */
	VRX_BUFFER_COPY_SRC = 1u << 3, /**< Upload source. */
	VRX_BUFFER_COPY_DST = 1u << 4, /**< Readback destination. */
	VRX_BUFFER_COMPUTE  = 1u << 5, /**< GPU compute storage read and write. */
	VRX_BUFFER_INDIRECT = 1u << 6, /**< Indexed argument or count fetch. */
} vrx_buffer_usage_t;

/** @brief Packed 20-byte indexed draw command for both native APIs. */
typedef struct {
	uint32_t index_count;    /**< Indices in the selected mesh. */
	uint32_t instance_count; /**< Instances in this draw. */
	uint32_t first_index;    /**< Index offset within the bound slice for runs, otherwise zero. */
	int32_t  vertex_offset;  /**< Zero for bound slices. */
	uint32_t first_instance; /**< Run record offset relative to the base, otherwise zero. */
} vrx_indexed_arguments_t;

/** @brief Allocation-independent buffer description. */
typedef struct {
	uint32_t           byte_size;  /**< Nonzero byte capacity. */
	vrx_buffer_usage_t usage;      /**< Required access. */
	vrx_memory_class_t memory;     /**< Placement. */
	const char        *debug_name; /**< Optional name copied by the registry. */
} vrx_buffer_desc_t;

/** @brief A bounded byte range, shared by static and frame geometry. */
typedef struct {
	vrx_buffer_handle_t buffer;      /**< Generational identity. */
	uint32_t            byte_offset; /**< Absolute byte offset. */
	uint32_t            byte_size;   /**< Accessible byte length. */
} vrx_buffer_slice_t;

/** @brief Allocate a persistent owned buffer at setup. Serialize with producers.
 *  @param[in,out] resources Backend registry.
 *  @param[in] desc Buffer description copied on success.
 *  @param[out] out New handle on success.
 *  @return False on invalid input, allocation failure or exhaustion.
 */
bool vrx_buffer_create(vrx_resources_t *resources, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/** @brief Invalidate a persistent or imported handle after joining producers.
 *  Existing recording and fence references retain the allocation.
 *  @param[in,out] resources Backend registry.
 *  @param[in] buffer Live handle to release.
 *  @return False for a stale, foreign or frame handle.
 */
bool vrx_buffer_release(vrx_resources_t *resources, vrx_buffer_handle_t buffer);
