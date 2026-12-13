#pragma once

/** @file
 *  @brief Typed, opaque resource identities. Zero is invalid for every type.
 */
#include <stdint.h>

/** @brief Registry of resources belonging to one backend. */
typedef struct vrx_resources vrx_resources_t;

/** @brief Generational buffer handle. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_buffer_handle_t;

/** @brief Generational texture handle. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_texture_handle_t;

/** @brief Generational sampler handle. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_sampler_handle_t;

/** @brief Generational pipeline handle. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_pipeline_handle_t;

/** @brief Generational material handle. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_material_handle_t;

/** @brief Generational identity for registered geometry. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_geometry_handle_t;

/** @brief Ownership and validity independent of a resource description. */
typedef enum {
	VRX_LIFETIME_PERSISTENT, /**< Owned until release and completion. */
	VRX_LIFETIME_FRAME,      /**< Current recording generation only. */
	VRX_LIFETIME_TRANSIENT,  /**< Reserved for graph-scheduled use. */
	VRX_LIFETIME_IMPORTED,   /**< Borrowed from an external owner. */
} vrx_resource_lifetime_t;
