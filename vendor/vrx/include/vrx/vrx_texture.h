#pragma once
/** @file
 * @brief Allocation identities and subresources of borrowed images.
 */
#include "vrx/vrx_resource.h"

/** @brief Independently addressable image aspects. */
typedef enum {
	VRX_ASPECT_COLOR   = 1u, /**< Color data. */
	VRX_ASPECT_DEPTH   = 2u, /**< Depth data. */
	VRX_ASPECT_STENCIL = 4u  /**< Stencil data. */
} vrx_aspect_t;

/** @brief Portable range in the underlying image, independent of the native view and sampler. */
typedef struct {
	vrx_texture_handle_t texture;     /**< Shared by views of one image lifetime. */
	uint32_t             first_mip;   /**< First mip level. */
	uint32_t             mip_count;   /**< Positive mip count. */
	uint32_t             first_layer; /**< First array layer. */
	uint32_t             layer_count; /**< Positive layer count. */
	uint32_t             aspects;     /**< Color, depth, stencil or depth and stencil. */
} vrx_texture_view_t;

/** @brief Borrowed fragment views in binding order. */
typedef struct {
	const vrx_texture_view_t *views; /**< One per sampler slot. */
	uint32_t                  count; /**< Number of slots. */
} vrx_material_views_t;

/** @brief Setup. Assign once per underlying borrowed image. No ownership transfer.
 * @return Fresh identity or zero on identity exhaustion.
 */
vrx_texture_handle_t vrx_texture_identity(void);
