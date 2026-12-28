#pragma once
/** @file
 * @brief Logical render pass declarations in execution order.
 */
#include "vrx/vrx_phase.h"
#include "vrx/vrx_resource.h"
#include <stdint.h>

/** @brief Maximum simultaneous windows per managed renderer, including the first. */
#define VRX_MAX_WINDOW_TARGETS 16

/** @brief Initial attachment contents. */
typedef enum {
	VRX_CLEAR,       /**< Initialize to the clear color. */
	VRX_LOAD,        /**< Preserve a preceding stored result. */
	VRX_LOAD_DISCARD /**< Prior contents are irrelevant. */
} vrx_load_op_t;

/** @brief Final attachment contents. */
typedef enum {
	VRX_STORE,        /**< Preserve results. */
	VRX_STORE_DISCARD /**< Results may be discarded. */
} vrx_store_op_t;

/** @brief Logical color attachment operations. */
typedef struct {
	vrx_load_op_t  load;     /**< Initialization. */
	vrx_store_op_t store;    /**< Preservation. */
	float          clear[4]; /**< RGBA for VRX_CLEAR. */
} vrx_color_attachment_t;

/** @brief One logical render pass, including clear-only passes. */
typedef struct {
	uint32_t                id;          /**< Unique identifier through 255, independent of position. */
	vrx_color_attachment_t  color;       /**< Color attachment declaration. */
	const vrx_phase_desc_t *phases;      /**< Ordered phase array. */
	uint32_t                phase_count; /**< Number of phases. */
	vrx_target_handle_t     target;      /**< Live window handle or zero for the original destination. */
} vrx_pass_desc_t;
