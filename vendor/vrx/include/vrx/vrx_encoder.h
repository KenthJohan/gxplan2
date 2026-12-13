#pragma once
/** @file
 * @brief Exclusive worker recording into reusable arenas.
 */
#include "vrx/vrx_gcmd.h"
#include <stdbool.h>

/** @brief Fixed worker storage allocated at setup. */
typedef struct {
	size_t workers;       /**< Number of independent producers. */
	size_t draws;         /**< Maximum packets per worker. */
	size_t payload_bytes; /**< Sum of copied draw sizes per worker. */
} vrx_encoder_desc_t;

/** @brief Ordering constraints shared by both draw types. */
typedef enum {
	VRX_BOUNDARY_BEFORE = 1u, /**< Split the ordering interval before this draw. */
	VRX_SIDE_EFFECT     = 2u  /**< Isolate this observable operation on both sides. */
} vrx_order_flags_t;

/** @brief Logical draw metadata. Checked before compact storage. */
typedef struct {
	uint32_t pass;     /**< Logical pass ID. */
	uint32_t phase;    /**< Index within this pass. */
	uint32_t pipeline; /**< Pipeline table index through 65535. */
	uint32_t material; /**< Material table index through 65535. */
	uint32_t depth;    /**< Increasing distance. */
	uint32_t sequence; /**< Unique logical position within this phase. */
	uint32_t flags;    /**< Combination of vrx_order_flags_t. */
} vrx_draw_t;

/** @brief Single-writer encoder valid for one recording generation. */
typedef struct {
	struct vrx_worker *worker;     /**< Private worker storage. */
	uint64_t           generation; /**< Captured frame identity. */
} vrx_encoder_t;

/** @brief Hot path. Copy an indexed draw and pin its buffers.
 * @param encoder Exclusive current worker.
 * @param draw Logical metadata.
 * @param cmd Indexed payload to copy.
 * @return False on invalid input, sealing or exhaustion.
 */
bool vrx_encoder_indexed(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_gcmd_indexed_t *cmd);

/** @brief Hot path. Copy an array draw and pin its buffers.
 * @param encoder Exclusive current worker.
 * @param draw Logical metadata.
 * @param cmd Array payload to copy.
 * @return False on invalid input, sealing or exhaustion.
 */
bool vrx_encoder_array(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_gcmd_array_t *cmd);
