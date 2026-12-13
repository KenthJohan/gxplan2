#pragma once

/** @file
 *  @brief Typed draw commands.
 */

#include <stdint.h>
#include <stddef.h>
#include "vrx/vrx_geometry.h"

/** @brief Indexed-draw behavioral flags. */
typedef enum {
	/** Permit adjacent compatible indexed commands to become one instanced draw.
	 *  The caller asserts that combining these draws preserves required order and
	 *  that all referenced transforms are contiguous per command.
	 */
	VRX_GCMD_INDEXED_BATCHABLE = 1u << 0,
} vrx_gcmd_indexed_flags_t;

/** @brief Indexed draw payload recorded in a command stream. */
typedef struct {
	vrx_geometry_t     geometry;       /**< Indexed geometry. */
	vrx_buffer_slice_t transforms;     /**< Current frame matrix range. */
	uint32_t           instance_count; /**< Positive number of consecutive matrices. */
	/** Combination of @ref vrx_gcmd_indexed_flags_t values. */
	uint32_t flags;
} vrx_gcmd_indexed_t;

/** @brief Non-indexed draw payload carrying one inline model matrix. */
typedef struct {
	float          model_matrix[16]; /**< Column-major model matrix expected by the shader. */
	vrx_geometry_t geometry;         /**< Non-indexed geometry. */
	uint32_t       instance_count;   /**< Number of instances; must be nonzero. */
} vrx_gcmd_array_t;
