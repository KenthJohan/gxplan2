#pragma once
/** @file
 * @brief Reusable graph structure, compiled schedules and revision ownership.
 */
#include "vrx/vrx_graph.h"

/** @brief A supported combination of terminal reads. Effects are always live. */
typedef struct {
	const vrx_root_t *roots; /**< Whole versions selected together. */
	uint32_t          count; /**< Zero for effects only. */
} vrx_root_set_t;

/** @brief Optional buffer contract. Omitted versions are fixed-size raw bytes. */
typedef struct {
	vrx_version_id_t version;          /**< Buffer version ID. */
	vrx_layout_t     layout;           /**< Array interpretation, zero for raw bytes. */
	uint32_t         length_parameter; /**< Equal nonzero IDs share a frame-supplied active byte length. */
} vrx_plan_buffer_t;

/** @brief Graph-owned storage. Kind and buffer size come from the slot's versions. */
typedef struct {
	uint32_t slot;   /**< Unique abstract slot, up to 224 transient declarations per plan. */
	uint32_t width;  /**< Maximum color width, zero for buffers. */
	uint32_t height; /**< Maximum color height, zero for buffers. */
	bool     bgra;   /**< BGRA8 instead of RGBA8 UNORM. False for buffers. */
} vrx_transient_t;

/** @brief Physical use bounds in one selected schedule. */
typedef struct {
	vrx_transient_t    storage;          /**< Allocation contract. */
	uint32_t           bytes;            /**< Maximum buffer extent, zero for color. */
	vrx_buffer_usage_t usage;            /**< Inferred buffer roles. */
	uint32_t           length_parameter; /**< Active byte parameter, zero for fixed size. */
	uint32_t           first;            /**< First physical use, zero if culled. */
	uint32_t           last;             /**< Last inclusive step or exit, zero if culled. */
	bool               exported;         /**< A terminal reader retains this storage at exit. */
} vrx_transient_use_t;

/** @brief Borrowed setup data. Use abstract slots and handle-free ranges.
 * Render accesses bound a variable draw list. Leave concrete draws, frame
 * writes and dispatch commands absent. Compute prefixes require indexed
 * output, a typed candidate version and one read input.
 */
typedef struct {
	const vrx_version_t      *versions;        /**< Produced and initialized versions. */
	uint32_t                  version_count;   /**< Number of versions. */
	const vrx_logical_pass_t *passes;          /**< Ordered phase membership. */
	uint32_t                  pass_count;      /**< Number of passes. */
	const vrx_work_t         *work;            /**< Stable operations, effects, accesses and color actions. */
	uint32_t                  work_count;      /**< Number of groups, at most 65536. */
	const vrx_edge_t         *edges;           /**< Additional required order. */
	uint32_t                  edge_count;      /**< Number of edges. */
	const vrx_plan_buffer_t  *buffers;         /**< Layout and range parameters keyed by version. */
	uint32_t                  buffer_count;    /**< Number of buffer contracts. */
	const vrx_root_set_t     *choices;         /**< All legal terminal selections. */
	uint32_t                  choice_count;    /**< At least one choice. */
	const vrx_transient_t    *transients;      /**< Produced slots allocated by VRX. */
	uint32_t                  transient_count; /**< Number of owned slots. */
	bool                      disable_pooling; /**< Independent allocations, released at retirement. */
} vrx_graph_definition_t;

/** @brief One physical pass in a compiled single-queue schedule. */
typedef struct {
	uint32_t               step;        /**< First one-based live step in the graph schedule. */
	uint32_t               group_count; /**< Consecutive render groups, each with its own ID and order. */
	vrx_color_attachment_t color;       /**< First load and clear values, final store. */
	uint32_t               target;      /**< Zero for frame color or a one-based transient index. */
} vrx_plan_pass_t;

/** @brief Conservative pipeline scopes for one live dependency.
 * Use one bit per vrx_stage_t. Pure order constraints have zero scopes.
 */
typedef struct {
	uint32_t source;      /**< Earlier stages participating in a memory hazard. */
	uint32_t destination; /**< Later stages waiting for them. */
} vrx_plan_sync_t;

/** @brief Immutable schedule for one root choice. */
typedef struct {
	const vrx_graph_t         *graph;           /**< Live accesses, dependencies and lifetime bounds. */
	const vrx_plan_sync_t     *sync;            /**< One scope pair per graph dependency, in the same order. */
	const vrx_plan_pass_t     *passes;          /**< Physical passes in execution order. */
	uint32_t                   pass_count;      /**< Number of physical render passes. */
	const vrx_transient_use_t *transients;      /**< Physical lifetimes in declaration order. */
	uint32_t                   transient_count; /**< Includes culled slots. */
	bool                       disable_pooling; /**< Use the independent storage control. */
} vrx_plan_schedule_t;

/** @brief Owned immutable plan revision. */
typedef struct vrx_execution_plan vrx_execution_plan_t;

/** @brief One retained selection. Treat as read-only and do not copy.
 * The instance owns no mapped resources or recorded commands.
 */
typedef struct {
	vrx_execution_plan_t      *plan;     /**< Retained owner, null on failed acquisition. */
	uint64_t                   revision; /**< Stable across selections of the same plan. */
	uint32_t                   choice;   /**< Index of the selected root set. */
	const vrx_plan_schedule_t *schedule; /**< Borrowed until frame release. */
} vrx_plan_frame_t;

/** @brief Setup. Validate all branches and compile all root choices.
 * @param definition Borrowed only for this call.
 * @return Owned revision or NULL. See vrx_logical_error.
 */
vrx_execution_plan_t *vrx_plan_compile(const vrx_graph_definition_t *definition);

/** @brief Inspect all declarations, including dead groups and buffer parameters.
 * @param plan A retained revision.
 * @return Immutable definition borrowed for the revision's lifetime.
 */
const vrx_graph_definition_t *vrx_plan_definition(const vrx_execution_plan_t *plan);

/** @brief Frame boundary. Select a schedule without rebuilding the graph.
 * @param plan An owned revision.
 * @param choice Zero-based root choice.
 * @return Retained selection for vrx_plan_frame_release, or zero on failure.
 */
vrx_plan_frame_t vrx_plan_frame_acquire(vrx_execution_plan_t *plan, uint32_t choice);

/** @brief Release and clear a joined frame selection.
 * @param frame Instance returned by vrx_plan_frame_acquire.
 */
void vrx_plan_frame_release(vrx_plan_frame_t *frame);

/** @brief Drop the application reference. Outstanding instances remain valid.
 * @param plan Result of vrx_plan_compile or NULL.
 */
void vrx_plan_release(vrx_execution_plan_t *plan);
