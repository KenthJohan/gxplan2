#pragma once
/** @file
 * @brief Logical render pass declarations in execution order.
 */
#include "vrx/vrx_phase.h"
#include <stdint.h>

/** @brief Color destination supplied at submission. */
typedef enum {
	VRX_FRAME_COLOR /**< Swapchain or the backend's offscreen target. */
} vrx_target_t;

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
	vrx_target_t   target;   /**< Frame color for explicit passes. Plans also encode one-based transient indices. */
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
} vrx_pass_desc_t;
