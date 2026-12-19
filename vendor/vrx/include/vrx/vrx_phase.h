#pragma once
/** @file
 * @brief Within-phase ordering permissions. Logical sequence resolves all ties.
 */

/** @brief Order permitted inside a phase interval. */
typedef enum {
	VRX_PHASE_STRICT,        /**< Painter order, the default. */
	VRX_PHASE_FRONT_TO_BACK, /**< Increasing depth. */
	VRX_PHASE_BACK_TO_FRONT, /**< Decreasing depth across state changes. */
	VRX_PHASE_OPAQUE,        /**< Group state then increasing depth. */
	VRX_PHASE_UNORDERED      /**< Permit arbitrary ordering between boundaries. */
} vrx_phase_order_t;

/** @brief One ordered group within a logical pass. */
typedef struct {
	vrx_phase_order_t order; /**< Required ordering policy. */
} vrx_phase_desc_t;
