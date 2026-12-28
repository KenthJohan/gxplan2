#pragma once

/** @file
 *  @brief Typed, opaque resource identities. Zero is invalid for every type.
 */
#include <stdint.h>

/** @brief Registry of resources belonging to one backend. */
typedef struct vrx_resources vrx_resources_t;

/** @brief Borrowed output key. Valid only for its submitting registry and generation. */
typedef struct {
	const vrx_resources_t *resources;  /**< Owner, valid until teardown. */
	uint64_t               generation; /**< Recording that produced the output. */
	uint32_t               slot;       /**< Graph storage slot. */
} vrx_output_t;

/** @brief Managed window identity. Zero in a pass selects the original target. */
typedef struct {
	uint64_t id; /**< Opaque slot and generation. */
} vrx_target_handle_t;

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
	VRX_LIFETIME_TRANSIENT,  /**< Graph-owned through slot completion. */
	VRX_LIFETIME_IMPORTED,   /**< Borrowed from an external owner. */
} vrx_resource_lifetime_t;
