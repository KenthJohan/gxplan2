#pragma once
/** @file
 * @brief Portable analysis of live logical work and its execution constraints.
 */
#include "vrx/vrx_logical.h"

/** @brief Reasons for ordering two live operations. */
typedef enum {
	VRX_DEP_ORDER = 1u, /**< Explicit edge or required group order. */
	VRX_DEP_RAW   = 2u, /**< Producer before reader of the selected version. */
	VRX_DEP_WAR   = 4u, /**< Reader before reuse of its storage. */
	VRX_DEP_WAW   = 8u  /**< Writer before another writer reuses its storage. */
} vrx_dependency_reason_t;

/** @brief One constraint between live operations. */
typedef struct {
	vrx_work_id_t before;  /**< Predecessor. */
	vrx_work_id_t after;   /**< Successor. */
	uint32_t      reasons; /**< Combined vrx_dependency_reason_t bits. */
} vrx_dependency_t;

/** @brief Inclusive single-queue use of part of the version that supplies the data. */
typedef struct {
	vrx_version_id_t version; /**< Original source, including inherited bytes. */
	vrx_region_t     range;   /**< Bytes or texture subresources at the declared bounds. */
	uint32_t         first;   /**< Zero for entry, otherwise the one-based writing step. */
	uint32_t         last;    /**< Last live use, or live_count plus one for an exit root. */
} vrx_lifetime_t;

/** @brief Immutable schedule at work group granularity. */
typedef struct {
	const vrx_work_group_t *const *schedule;         /**< Live groups in topological order, smallest ready work ID first. */
	uint32_t                       live_count;       /**< Number of scheduled groups. */
	const vrx_dependency_t        *dependencies;     /**< Live constraints sorted by before and after IDs. */
	size_t                         dependency_count; /**< Number of unique ordered pairs. */
	const vrx_lifetime_t          *lifetimes;        /**< Disjoint regions per version, in unspecified order. */
	size_t                         lifetime_count;   /**< Number of regions. */
} vrx_graph_t;

/** @brief Frame boundary. Validate producers, cull work and order the remaining operations.
 * @param logical Validated declarations borrowed through vrx_graph_free.
 * @return Owned graph or NULL on failure. See vrx_logical_error.
 */
vrx_graph_t *vrx_graph_build(const vrx_logical_t *logical);

/** @brief Release graph storage before freeing the logical declarations.
 * @param graph Result of vrx_graph_build or NULL.
 */
void vrx_graph_free(vrx_graph_t *graph);
