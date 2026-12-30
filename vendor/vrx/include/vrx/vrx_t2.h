#pragma once

/** @file
 *  @brief Tier-2 command encoding.
 *
 *  Command lists are a compact backend-neutral replay format. Their binary
 *  layout is consumed by VRX backends and is not intended as a serialization or
 *  file interchange format.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "vrx/vrx_gring.h"
#include "vrx/vrx_pass.h"

/** @brief Compilation policy, independent of the caller's ordering contract. */
typedef enum {
	VRX_COMPILE_OPTIMIZED, /**< Combine compatible adjacent draws and copies. */
	VRX_COMPILE_REFERENCE, /**< Emit individual draws and separate copies. */
} vrx_compile_mode_t;

/** @brief GPU storage in logical bytes, excluding driver alignment and metadata. */
typedef struct {
	uint64_t peak_live; /**< Maximum simultaneously live bytes. */
	uint64_t bound;     /**< Capacity used by this frame, counting each allocation once. */
	uint64_t allocated; /**< Capacity newly allocated during this compile. */
	uint64_t retained;  /**< Total capacity held across all frame slots. */
	uint32_t hits;      /**< Reused slot bindings. */
	uint32_t misses;    /**< Newly allocated slot bindings. */
	uint32_t aliases;   /**< Additional native objects sharing device memory. */
} vrx_transient_stats_t;

/** @brief Frame upload demand in logical bytes, independent of physical routing. */
typedef struct {
	uint32_t reservations;   /**< All joined producer requests, including dead branches. */
	uint32_t useful_bytes;   /**< Producer payload, excluding tails and gaps. */
	uint32_t entry_bytes;    /**< Producer bytes in the upload prefix, including tails. */
	uint32_t tables;         /**< CPU table requests for live indexed draws. */
	uint32_t table_bytes;    /**< CPU table bytes, excluding alignment gaps. */
	uint32_t occupied_bytes; /**< Staging high water summed over active partitions. */
} vrx_upload_stats_t;

/** @brief Statistics for one successful compile, including its sorted input. */
typedef struct {
	uint32_t              input_draws;       /**< T1 draws. */
	uint32_t              emitted_draws;     /**< T2 draws. */
	uint32_t              batches;           /**< Runs combining two or more draws. */
	uint64_t              instances;         /**< Total instances including arrays, using capacity for GPU prefixes. */
	uint32_t              pipeline_changes;  /**< Pipeline binds. */
	uint32_t              material_changes;  /**< Material binds. */
	uint64_t              sampler_changes;   /**< Bound fragment texture/sampler pairs. */
	uint64_t              buffer_changes;    /**< Vertex, index and storage binds. */
	uint32_t              requested_copies;  /**< Staging allocations and live scheduled copies. */
	uint32_t              emitted_copies;    /**< T2 uploads and device copies. */
	uint64_t              useful_bytes;      /**< Useful upload and scheduled copy bytes. */
	uint64_t              transferred_bytes; /**< T2 upload and device copy bytes. */
	uint64_t              peak_bytes;        /**< Frame working set as defined in the README. */
	uint64_t              t1_bytes;          /**< Occupied worker packet bytes. */
	uint64_t              gather_ns;         /**< Gather joined worker packets. */
	uint64_t              partition_ns;      /**< Schedule and partition by phase. */
	uint64_t              sort_ns;           /**< Phase-local key generation and ordering. */
	uint64_t              batch_ns;          /**< Batch formation within compilation. */
	uint64_t              resolve_ns;        /**< Resolve pinned resources and join graph selections. */
	uint64_t              validate_ns;       /**< Check draw contracts. */
	uint64_t              instance_ns;       /**< Gather instance data. */
	uint64_t              allocate_ns;       /**< Reserve the instance suffix and assign ordered table ranges. */
	uint64_t              copy_ns;           /**< Plan transfers. */
	uint64_t              emit_ns;           /**< Encode commands including sizing, reservation and any dispatch and joins. */
	uint64_t              compile_ns;        /**< Full compilation including ordering. */
	uint32_t              declared_groups;   /**< All logical graph operations before culling. */
	uint32_t              live_groups;       /**< Scheduled operations before physical merging. */
	uint32_t              dispatches;        /**< Live compute commands. */
	uint32_t              render_groups;     /**< Live graph render groups, including empty groups. */
	uint32_t              render_passes;     /**< Physical passes, including explicit passes. */
	uint32_t              attachment_loads;  /**< Physical color loads preserving previous contents. */
	uint32_t              attachment_stores; /**< Physical color stores preserving results. */
	vrx_transient_stats_t transient;         /**< Graph storage at successful binding. */
	vrx_upload_stats_t    uploads;           /**< Joined and scheduled upload demand. */
} vrx_compile_stats_t;

/** @brief Reusable command list. Treat the owned byte stream as opaque. */
typedef struct {
	const uint8_t               *buffer;        /**< Read-only view of the list-owned commands. */
	size_t                       head;          /**< Number of valid bytes. */
	size_t                       capacity;      /**< Allocation capacity in bytes. */
	const vrx_gring_allocator_t *ring;          /**< Frame whose staging data is referenced. */
	uint64_t                     generation;    /**< Frame identity captured during compilation. */
	uint32_t                     staging_size;  /**< Staging high water including padding and gaps. */
	uint64_t                     plan_revision; /**< Frozen upload plan within this frame. */
	vrx_compile_stats_t          stats;         /**< Cleared on reset or failure. */
	struct vrx_workspace        *workspace;     /**< Private reusable compiler storage. */
} vrx_t2cmd_list_t;

/** @brief Initialize an empty command list.
 *  @param[out] list List object to initialize.
 *  @note Setup-only constant-time operation; no heap allocation occurs.
 */
void vrx_t2cmd_list_init(vrx_t2cmd_list_t *list);

/** @brief Release command-list storage and zero the object.
 *  @param[in,out] list List to release.
 *  @note Not a hot path. Do not race with compile or replay.
 */
void vrx_t2cmd_list_free(vrx_t2cmd_list_t *list);

/** @brief Discard encoded commands while retaining peak capacity.
 *  @param[in,out] list List to clear.
 *  @note Frame-boundary hot path. Constant-time and allocation-free; prefer it
 *  through @ref vrx_frame_compile instead of freeing and reinitializing per frame.
 */
void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list);
