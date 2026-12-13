#pragma once
/** @file
 * @brief Begin, record, compile and submit joined frames.
 */
#include "vrx/vrx_encoder.h"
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

/** @brief Teardown after all producers and compilers finish.
 * @param frame Frame storage to release.
 */
void vrx_frame_fini(vrx_frame_t *frame);
