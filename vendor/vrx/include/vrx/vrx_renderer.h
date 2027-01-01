#pragma once
/** @file
 * @brief Renderer-owned recording, compilation and backend submission.
 */
#include "vrx/vrx_frame.h"
#include "vrx/vrx_logical.h"
#include "vrx/vrx_backend.h"

/** @brief Stable owner of one recording and its outstanding submissions. */
typedef struct vrx_renderer vrx_renderer_t;

/** @brief A dense GPU array with stable slots and immutable occupant identities. */
typedef struct {
	vrx_layout_t    layout;      /**< Nonzero shader layout with a whole-word stride. */
	uint32_t        count;       /**< Total capacity including vacant records. */
	const uint32_t *generations; /**< One generation per slot, zero for vacant. Copied. */
} vrx_table_desc_t;

/** @brief Setup. Create a resident table. Release with vrx_renderer_release_buffer.
 * @param renderer Idle managed renderer.
 * @param desc Layout and current occupant identities.
 * @param data Optional full initial contents. Produce missing bytes before reading.
 * @param[out] out Allocation identity, valid through release.
 * @return True on successful creation and optional setup upload.
 */
bool vrx_renderer_table(vrx_renderer_t *renderer, const vrx_table_desc_t *desc, const void *data, vrx_buffer_handle_t *out);

/** @brief Setup options. Zero capacity fields select the documented defaults. */
typedef struct {
	vrx_frame_limits_t    limits;                 /**< Per-slot budgets. */
	vrx_encoder_desc_t    encoders;               /**< Worker count and per-worker budgets. */
	uint32_t              max_instances_per_draw; /**< Zero selects the device ceiling. */
	vrx_compile_mode_t    mode;                   /**< Optimized by default. */
	const vrx_executor_t *executor;               /**< NULL for inline, otherwise borrowed and immutable until destroy. */
} vrx_renderer_desc_t;

/** @brief Measurements valid until next begin or compile. */
typedef struct {
	vrx_compile_stats_t compile;       /**< Successful compilation counters. */
	size_t              command_bytes; /**< Occupied T2 bytes. */
	uint64_t            cpu_frame_ns;  /**< Begin through submission including slot wait. */
	vrx_frame_outcome_t outcome;       /**< Current submission outcome. */
} vrx_renderer_stats_t;

/** @brief Query the selected device before choosing workload limits.
 * @param renderer Live renderer.
 * @return Supported targets and instance ceiling.
 */
vrx_capabilities_t vrx_renderer_capabilities(const vrx_renderer_t *renderer);

/** @brief Teardown. Cancel, drain and free all owned resources.
 * @param renderer Renderer or NULL.
 * @return False on failed wait. Retry with the same renderer.
 */
bool vrx_renderer_destroy(vrx_renderer_t *renderer);

/** @brief Get the original window target.
 * @param renderer Live renderer.
 * @return Window handle, or zero for offscreen or a released window.
 */
vrx_target_handle_t vrx_renderer_default_target(const vrx_renderer_t *renderer);

/** @brief Drain presentation and release a window between frames.
 * @param renderer Window owner.
 * @param target Live window registration, including the original window.
 * @return False on a stale or foreign handle, active frame or failed wait.
 */
bool vrx_renderer_release_target(vrx_renderer_t *renderer, vrx_target_handle_t target);

/** @brief Setup. Create persistent storage between frames.
 * @param renderer Live renderer.
 * @param desc Buffer description.
 * @param data Optional initial GPU bytes covering the entire buffer.
 * @param out New buffer handle.
 * @return False on failure. No handle is published.
 */
bool vrx_renderer_buffer(vrx_renderer_t *renderer, const vrx_buffer_desc_t *desc, const void *data, vrx_buffer_handle_t *out);

/** @brief Invalidate a buffer after joining workers. Recorded draws and compiled copies retain it.
 * @param renderer Live renderer.
 * @param handle Live identity.
 * @return False on stale or foreign handle.
 */
bool vrx_renderer_release_buffer(vrx_renderer_t *renderer, vrx_buffer_handle_t handle);

/** @brief Invalidate a pipeline after joining workers. Recorded draws retain it.
 * @param renderer Live renderer.
 * @param handle Live identity.
 * @return False on stale or foreign handle.
 */
bool vrx_renderer_release_pipeline(vrx_renderer_t *renderer, vrx_pipeline_handle_t handle);

/** @brief Invalidate a material after joining workers. Recorded draws retain it.
 * @param renderer Live renderer.
 * @param handle Live identity.
 * @return False on stale or foreign handle.
 */
bool vrx_renderer_release_material(vrx_renderer_t *renderer, vrx_material_handle_t handle);

/** @brief Frame boundary. Acquire a slot and copy declarations.
 * @param renderer Live renderer.
 * @param desc Explicit pass schedule.
 * @return False on failure. A prior active frame remains active.
 */
bool vrx_renderer_begin(vrx_renderer_t *renderer, const vrx_frame_desc_t *desc);

/** @brief Frame boundary. Open a graph for recording with vrx_renderer_encoder.
 * @param renderer Managed renderer with no active generation.
 * @param target Single color view or zero for target-free work.
 * @return True on success. A prior active frame remains active on failure.
 */
bool vrx_renderer_begin_graph(vrx_renderer_t *renderer, vrx_texture_view_t target);

/** @brief Frame boundary. Retain one schedule until the next successful begin or teardown.
 * @param renderer Managed renderer with no active generation.
 * @param plan Owned plan revision. The caller may release it after success.
 * @param choice Zero-based root choice.
 * @param target Single color view or zero for target-free work.
 * @return True on success. A prior active frame remains active on failure.
 */
bool vrx_renderer_begin_plan(vrx_renderer_t *renderer, vrx_execution_plan_t *plan, uint32_t choice, vrx_texture_view_t target);

/** @brief Get one exclusive recording worker.
 * @param renderer Live renderer.
 * @param worker Zero-based worker index.
 * @return Encoder valid only for this recording generation.
 */
vrx_encoder_t vrx_renderer_encoder(vrx_renderer_t *renderer, size_t worker);

/** @brief Hot path. Reserve one contiguous frame array.
 * @param renderer Live renderer.
 * @param array Kind, count and layout as for vrx_gring_alloc.
 * @param out Writable span and destination.
 * @return False without consuming capacity on invalid input or exhaustion.
 */
bool vrx_renderer_alloc(vrx_renderer_t *renderer, const vrx_allocation_t *array, vrx_gring_slice_t *out);

/** @brief Frame boundary. Seal and compile joined inputs.
 * @param renderer Live renderer.
 * @return False on failure. Retry sealed inputs or cancel.
 */
bool vrx_renderer_compile(vrx_renderer_t *renderer);

/** @brief Frame boundary. Submit compiled commands.
 * @param renderer Live renderer.
 * @return False on failure or a skipped graph. Validation failure retains the mapping.
 */
bool vrx_renderer_submit(vrx_renderer_t *renderer);

/** @brief Frame boundary. Compile and submit joined inputs, cancelling on failure.
 * @param renderer Live renderer.
 * @return False on failure or a skipped graph. Inspect the outcome in renderer statistics.
 */
bool vrx_renderer_end(vrx_renderer_t *renderer);

/** @brief Frame boundary. Abandon joined work and drop pins.
 * @param renderer Live renderer.
 * @return False if inactive.
 */
bool vrx_renderer_cancel(vrx_renderer_t *renderer);

/** @brief Frame boundary. Inspect instrumentation.
 * @param renderer Live renderer.
 * @return Statistics for the current plan and submission.
 */
vrx_renderer_stats_t vrx_renderer_stats(vrx_renderer_t *renderer);

/** @brief Borrow the portable views of a registered material until release.
 * @param renderer Material owner.
 * @param material Live registration.
 * @param out Views in fragment binding order.
 * @return False for a stale material or missing view metadata.
 */
bool vrx_renderer_material_views(const vrx_renderer_t *renderer, vrx_material_handle_t material, vrx_material_views_t *out);

/** @brief Frame boundary. Describe one managed write after compilation and before submission.
 * @param renderer Active managed renderer.
 * @param request Original reservation index.
 * @param id Application-assigned result name.
 * @param out Write version on success.
 * @return False for expired or invalid requests.
 */
bool vrx_renderer_upload_version(const vrx_renderer_t *renderer, uint32_t request, vrx_version_id_t id, vrx_version_t *out);

/** @brief Register a compute pipeline between frames.
 * @param renderer Active device owner.
 * @param desc Shader and binding counts.
 * @param out Registered handle on success.
 * @return False on unsupported configuration or creation failure.
 */
bool vrx_renderer_compute_pipeline(vrx_renderer_t *renderer, const vrx_compute_desc_t *desc, vrx_compute_handle_t *out);

/** @brief Release a compute pipeline. Compiled and submitted uses retain it.
 * @param renderer Device owner.
 * @param pipeline Live identity.
 * @return False for a stale or foreign handle.
 */
bool vrx_renderer_release_compute(vrx_renderer_t *renderer, vrx_compute_handle_t pipeline);
