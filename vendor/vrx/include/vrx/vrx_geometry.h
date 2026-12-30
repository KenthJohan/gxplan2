#pragma once

/** @file
 *  @brief Geometry bindings for indexed and array draws.
 */
#include "vrx/vrx_buffer.h"

/** @brief Index format, encoded as bytes per element. */
typedef enum {
	VRX_INDEX_NONE = 0, /**< Non-indexed geometry. */
	VRX_INDEX_U16  = 2, /**< Unsigned 16-bit indices. */
	VRX_INDEX_U32  = 4, /**< Unsigned 32-bit indices. */
} vrx_index_format_t;

/** @brief Bound geometry. Indexed runs select subranges of the bound indices. */
typedef struct {
	vrx_buffer_slice_t vertices;      /**< Four-byte aligned vertex data. */
	vrx_buffer_slice_t indices;       /**< Element-aligned index data or zero for arrays. */
	uint32_t           vertex_stride; /**< Nonzero vertex pitch in bytes, divisible by four. */
	vrx_index_format_t index_format;  /**< Element width belongs to the binding. */
	uint32_t           count;         /**< Bound index count or array vertex count. */
} vrx_geometry_t;
