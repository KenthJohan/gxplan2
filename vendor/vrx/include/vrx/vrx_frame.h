#pragma once
/** @file
 * @brief Begin, record, compile and submit joined frames.
 */
#include "vrx/vrx_encoder.h"
#include "vrx/vrx_plan.h"
#include "vrx/vrx_pass.h"
#include "vrx/vrx_t2.h"

/** @brief Explicit frame schedule copied at begin. */
typedef struct {
	const vrx_pass_desc_t *passes;     /**< Logical passes in execution order. */
	uint32_t               pass_count; /**< One through 256. */
} vrx_frame_desc_t;

/** @brief Reusable recording storage. Do not copy. */
typedef struct {
	struct vrx_recording *recording; /**< Private recording state. */
} vrx_frame_t;

/** @brief Setup. Allocate workers and their packet arenas.
 * @param frame Destination frame.
 * @param desc Per-worker capacities and worker count.
 * @return False for invalid sizes or allocation failure.
 */
bool vrx_frame_init(vrx_frame_t *frame, const vrx_encoder_desc_t *desc);

/** @brief Frame boundary. Claim a fresh mapped generation and copy its declarations.
 * @param frame Initialized frame with joined workers.
 * @param resources Active registry.
 * @param ring Active frame allocator from the same backend.
 * @param desc Ordered declarations for this generation.
 * @return False for invalid declarations, allocation failure or an unavailable generation.
 */
bool vrx_frame_begin(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, const vrx_frame_desc_t *desc);

/** @brief Frame boundary. Begin recording a graph on one target (zero for target-free work).
 * @param frame Initialized frame with joined workers.
 * @param resources Active registry.
 * @param ring Active frame allocator from the same backend.
 * @param target Single frame color view or zero.
 * @return False for invalid inputs, allocation failure or an unavailable generation.
 */
bool vrx_frame_begin_graph(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, vrx_texture_view_t target);

/** @brief Frame boundary. Bind a compiled plan to a fresh mapped generation.
 * @param frame Initialized frame. Retains this selection until next begin or teardown.
 * @param resources Active registry.
 * @param ring Active frame allocator from the same backend.
 * @param plan Owned plan revision.
 * @param choice Zero-based root choice.
 * @param target Single frame color view or zero for target-free work.
 * @return False for an unavailable generation, invalid inputs or allocation failure.
 */
bool vrx_frame_begin_plan(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring,
vrx_execution_plan_t *plan, uint32_t choice, vrx_texture_view_t target);

/** @brief Get an exclusive encoder for this generation.
 * @param frame Initialized frame.
 * @param worker Zero-based worker index.
 * @return Encoder rejecting writes if the worker is unavailable.
 */
vrx_encoder_t vrx_frame_encoder(const vrx_frame_t *frame, size_t worker);

/** @brief Frame boundary. Seal joined work, order and compile it.
 * @param frame Active frame. Retry uses identical sealed producer inputs.
 * @param list Reusable destination. Compilation replaces old plans.
 * @param mode Reference or optimized emission.
 * @return False on invalid input or exhaustion. Generated reservations roll back.
 */
bool vrx_frame_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode);

/** @brief One independent compiler job, indexed from zero. */
typedef bool (*vrx_compile_job_t)(void *context, uint32_t index);

/** @brief Caller-owned synchronous executor for joined frames. */
typedef struct {
	uint32_t workers; /**< Positive concurrency budget, independent of encoder count. */
	void    *user;    /**< Caller-owned pool or scheduler. */
	/** Run job(context, i) once for each i in [0,count), in any order.
	 * Publish inputs and join all started jobs before returning, even on failure.
	 * Return true only if all jobs ran and succeeded. Never retain context.
	 */
	bool (*dispatch)(void *user, uint32_t count, vrx_compile_job_t job, void *context);
} vrx_executor_t;

/** @brief Frame boundary. Compile with optional parallel stages on an existing pool.
 * Workers may read immutable material and sampler tables concurrently.
 * The resulting command and instance bytes match inline compilation.
 * All dispatched work joins before publishing a list or rolling back.
 * @param frame Active frame after all producers join.
 * @param list Reusable destination, replaced as in @ref vrx_frame_compile.
 * @param mode Reference or optimized emission.
 * @param executor Valid synchronous executor, immutable until return.
 * @return False on invalid input, dispatch failure or exhaustion. Generated reservations roll back.
 */
bool vrx_frame_compile_parallel(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode, const vrx_executor_t *executor);

/** @brief Teardown after all producers and compilers finish.
 * @param frame Frame storage to release.
 */
void vrx_frame_fini(vrx_frame_t *frame);
