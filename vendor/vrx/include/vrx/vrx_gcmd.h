#pragma once

/** @file
 *  @brief Typed draw commands.
 */

#include <stdint.h>
#include <stddef.h>
#include "vrx/vrx_geometry.h"

/** @brief Indexed-draw behavioral flags. */
typedef enum {
	/** Permit combining compatible draws and splitting at the backend limit.
	 *  The caller asserts that combining these draws preserves required order and
	 *  that the raw hardware instance ID is used only to fetch records.
	 */
	VRX_GCMD_INDEXED_BATCHABLE = 1u << 0,
	/** Gather logical sequence and original local instance ID after the payload byte offset. */
	VRX_GCMD_INDEXED_LOGICAL_IDS = 1u << 1,
} vrx_gcmd_indexed_flags_t;

/** @brief Indexed draw payload recorded in a command stream. */
typedef struct {
	vrx_geometry_t     geometry;       /**< Indexed geometry. */
	vrx_buffer_slice_t instances;      /**< Slice of one instance reservation. */
	uint32_t           instance_count; /**< Positive number of consecutive records. */
	/** Combination of @ref vrx_gcmd_indexed_flags_t values. */
	uint32_t flags;
	uint32_t instance_owner; /**< Original instance reservation from vrx_gring_slice_t, also for subranges. */
} vrx_gcmd_indexed_t;

/** @brief Non-indexed draw payload carrying one inline model matrix. */
typedef struct {
	float          model_matrix[16]; /**< Column-major model matrix expected by the shader. */
	vrx_geometry_t geometry;         /**< Non-indexed geometry. */
	uint32_t       instance_count;   /**< Number of instances; must be nonzero. */
} vrx_gcmd_array_t;
