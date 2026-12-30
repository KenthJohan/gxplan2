#pragma once
/** @file
 * @brief Shared execution and retirement for explicit command lists.
 */
#include "vrx/vrx_t2.h"
#include "vrx/vrx_compute.h"

/** @brief Frame result. A fence alone does not prove execution. */
typedef enum {
	VRX_FRAME_PENDING,  /**< No submit attempted for this recording. */
	VRX_FRAME_FAILED,   /**< Failure, possibly after partial execution. */
	VRX_FRAME_EMPTY,    /**< Culled without submission. */
	VRX_FRAME_SKIPPED,  /**< No image. The entire list was skipped and an empty submission fenced. */
	VRX_FRAME_SUBMITTED /**< Successful replay and submission. */
} vrx_frame_outcome_t;

/** @brief Supported output paths and per-command instance ceiling. */
typedef struct {
	bool                 presentation;            /**< Window presentation. */
	bool                 offscreen;               /**< Rendering to a borrowed target. */
	uint32_t             max_instances_per_draw;  /**< Positive device ceiling before application limits. */
	vrx_compute_limits_t compute;                 /**< Single-queue compute limits. */
	uint32_t             max_indirect_draws;      /**< Maximum indexed commands per indirect call. Zero disables it. */
	bool                 indirect_first_instance; /**< Indirect runs may address records by first instance. */
	bool                 indirect_count;          /**< Device-supplied command count enabled. */
} vrx_capabilities_t;

/** @brief Caller-owned explicit backend. Keep at a stable address until finalization.
 * Only max_instances_per_draw may be changed between frames.
 */
typedef struct {
	struct vrx_backend_state *state;                  /**< Private execution state. */
	vrx_resources_t          *resources;              /**< Owned registry. */
	vrx_gring_allocator_t     ring;                   /**< Staging reservations during recording. */
	uint32_t                  max_instances_per_draw; /**< Effective instance limit for the next begin. */
	uint64_t                  cpu_frame_ns;           /**< Begin through submission including slot wait. */
	vrx_frame_outcome_t       outcome;                /**< Current submission outcome. */
} vrx_backend_t;

/** @brief Query device limits at setup.
 * @param backend Initialized backend.
 * @return Supported targets and instance ceiling.
 */
vrx_capabilities_t vrx_backend_capabilities(const vrx_backend_t *backend);

/** @brief Begin a frame, waiting for slot reuse and mapping staging storage.
 *
 *  A previous fence may block this call. On success, producers may allocate
 *  through `ring` and write into returned CPU slices.
 *  The backend rotates the slot only after obtaining a completion token.
 *
 *  @param[in,out] backend Initialized, inactive backend.
 *  @return true on success, false with no active mapped frame on failure.
 *  @note Frame-boundary operation. Fence waits and mapping belong here; do not
 *  hide this call inside per-draw work.
 */
bool vrx_backend_begin(vrx_backend_t *backend);

/** @brief Abandon a mapped recording after producers join.
 *  @param[in,out] backend Active backend.
 *  @return False when there is no active recording.
 */
bool vrx_backend_cancel(vrx_backend_t *backend);

/** @brief Cancel recording, wait for GPU completion and release owned storage.
 *  @param[in,out] backend Backend to finalize after joining producers.
 *  @return False if waiting failed. The backend retains storage for a retry.
 */
bool vrx_backend_fini(vrx_backend_t *backend);

/** @brief Validate, upload, replay, and submit one compiled frame.
 *
 *  With an offscreen target the backend renders there and skips acquisition.
 *  Keep it alive until GPU completion. The default target is the swapchain.
 *  Validation occurs while staging remains mapped and must complete before the
 *  transfer buffer is unmapped. The command list remains caller-owned and is
 *  not modified or retained. A validation failure leaves the frame mapped and
 *  active for correction or finalization. An unfenced submission poisons the
 *  backend for later frames and requires finalization.
 *
 *  @param[in,out] backend Active backend.
 *  @param[in] list Compiled command list for the active frame.
 *  @return true when the frame command sequence was submitted and replayed
 *  successfully or the graph was empty. Missing images return false for graphs
 *  and true for explicit frames. Inspect outcome for skipped work.
 *  @warning Frame-submit hot boundary, not a draw hot path. This performs full
 *  command validation, upload encoding, command recording, and native submission;
 *  call it once after all producers and compilation have completed.
 */
bool vrx_backend_submit(vrx_backend_t *backend, const vrx_t2cmd_list_t *list);

/** @brief Register a compute pipeline between frames.
 * @param backend Active device owner.
 * @param desc Shader and binding counts.
 * @param out Registered handle on success.
 * @return False on unsupported configuration or creation failure.
 */
bool vrx_backend_compute_pipeline(vrx_backend_t *backend, const vrx_compute_desc_t *desc, vrx_compute_handle_t *out);

/** @brief Release a compute pipeline. Compiled and submitted uses retain it.
 * @param backend Device owner.
 * @param pipeline Live identity.
 * @return False for a stale or foreign handle.
 */
bool vrx_backend_release_compute(vrx_backend_t *backend, vrx_compute_handle_t pipeline);
