#pragma once
/** @file
 * @brief Buffer compute pipeline and dispatch contracts.
 */
#include "vrx/vrx_resource.h"
#include <stddef.h>

/** @brief Maximum total number of read-only and writable storage bindings. */
enum { VRX_COMPUTE_BINDINGS = 4 };

/** @brief Generation-checked compute pipeline. */
typedef struct {
	uint64_t id; /**< Opaque registration identity. */
} vrx_compute_handle_t;

/** @brief Compute shader interface. Match set and range conventions in the README. */
typedef struct {
	const uint32_t *code;       /**< SPIR-V with one main entry point. Borrowed during registration. */
	size_t          code_bytes; /**< Complete module size. */
	uint32_t        reads;      /**< Read-only buffers in set zero. */
	uint32_t        writes;     /**< Writable buffers in set one. At least one is required. */
} vrx_compute_desc_t;

/** @brief Queue limits for the buffer compute path. */
typedef struct {
	uint32_t groups[3];     /**< Maximum workgroup counts by axis. */
	uint32_t local[3];      /**< Maximum local sizes by axis. */
	uint32_t invocations;   /**< Maximum local product. Zero disables compute. */
	uint32_t storage_bytes; /**< Maximum addressable bytes per binding. */
} vrx_compute_limits_t;

/** @brief One direct compute dispatch. Bindings come from the work accesses. */
typedef struct {
	vrx_compute_handle_t pipeline;  /**< Registered on this backend. */
	uint32_t             groups[3]; /**< Positive X, Y, Z workgroup counts. */
} vrx_dispatch_t;
