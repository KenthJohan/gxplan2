#pragma once

/** @file
 *  @brief Backend-neutral resource identifiers and descriptions.
 */

#include <stdint.h>

/** @brief A buffer identifier. A zero generation is invalid. */
typedef struct {
	uint32_t slot;       /**< Resource table slot. */
	uint64_t generation; /**< Identity of this allocation in the slot. */
} vrx_buffer_handle_t;

/** @brief A texture identifier. A zero generation is invalid. */
typedef struct {
	uint32_t slot;       /**< Resource table slot. */
	uint64_t generation; /**< Identity of this allocation in the slot. */
} vrx_texture_handle_t;

/** @brief A registered swapchain identifier. A zero generation is invalid. */
typedef struct {
	uint32_t slot;       /**< Resource table slot. */
	uint64_t generation; /**< Identity of this registration. */
} vrx_swapchain_handle_t;

/** @brief Permitted buffer roles. */
typedef enum {
	VRX_BUFFER_VERTEX = 1u << 0,       /**< Vertex input. */
	VRX_BUFFER_INDEX = 1u << 1,        /**< Index input. */
	VRX_BUFFER_GRAPHICS_STORAGE = 1u << 2, /**< Shader storage read. */
} vrx_buffer_usage_t;

/** @brief Buffer creation and import metadata. */
typedef struct {
	uint32_t size;  /**< Buffer size in bytes. */
	uint32_t usage; /**< Combination of @ref vrx_buffer_usage_t values. */
} vrx_buffer_desc_t;

/** @brief Supported two-dimensional texture formats. */
typedef enum {
	VRX_TEXTURE_RGBA8_UNORM, /**< Four-channel normalized color. */
	VRX_TEXTURE_BGRA8_UNORM, /**< Blue-first normalized color. */
	VRX_TEXTURE_D32_FLOAT,   /**< 32-bit floating-point depth. */
} vrx_texture_format_t;

/** @brief Permitted texture roles. */
typedef enum {
	VRX_TEXTURE_SAMPLED = 1u << 0,      /**< Shader sampling. */
	VRX_TEXTURE_COLOR_TARGET = 1u << 1, /**< Color attachment. */
	VRX_TEXTURE_DEPTH_TARGET = 1u << 2, /**< Depth attachment. */
} vrx_texture_usage_t;

/** @brief Single-sample 2D texture creation and import metadata. */
typedef struct {
	uint32_t width;              /**< Width in pixels. */
	uint32_t height;             /**< Height in pixels. */
	vrx_texture_format_t format; /**< Texture format. */
	uint32_t usage;              /**< Combination of @ref vrx_texture_usage_t values. */
} vrx_texture_desc_t;
