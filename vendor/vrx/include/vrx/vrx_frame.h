#pragma once
/** @file
 * @brief Begin, record, compile and submit joined frames.
 */
#include "vrx/vrx_encoder.h"
#include "vrx/vrx_logical.h"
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
 * @param transforms Active matrix allocator from the same backend.
 * @param desc Ordered declarations for this generation.
 * @return False for invalid declarations, allocation failure or an unavailable generation.
 */
bool vrx_frame_begin(vrx_frame_t *frame, vrx_resources_t *resources, vrx_transforms_t *transforms, const vrx_frame_desc_t *desc);

/** @brief Frame boundary. Begin graph recording with a borrowed work table.
 * @param frame Initialized frame with joined workers.
 * @param resources Active registry.
 * @param transforms Active matrix allocator from the same backend.
 * @param desc Keep work identities fixed. Complete inputs before the first compile and retain through the last.
 * @return False for invalid work names, allocation failure or an unavailable generation.
 */
bool vrx_frame_begin_graph(vrx_frame_t *frame, vrx_resources_t *resources, vrx_transforms_t *transforms, const vrx_logical_desc_t *desc);

/** @brief Frame boundary. Describe a joined producer reservation before compilation.
 * @param frame Active frame after joining writers.
 * @param request Original reservation index from the producer slice.
 * @param id Application-assigned result name.
 * @param out Generation-scoped version, stable across recompilation.
 * @return False for an inactive frame, invalid ID or nonexistent producer.
 */
bool vrx_frame_producer_version(const vrx_frame_t *frame, uint32_t request, vrx_version_id_t id, vrx_version_t *out);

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
