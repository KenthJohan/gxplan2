#pragma once

/** @file
 *  @brief SDL GPU backend for compiled Tier-2 command lists.
 *
 *  The caller supplies the device, window, pipeline and material tables
 *  and owns imported buffers. Backend allocations and fences are private.
 */

#include "vrx/vrx_gring.h"
#include "vrx/vrx_t2.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

/** @brief Fragment sampler bindings for one material.
 *
 *  The backend borrows the sampler binding array. It must remain valid through
 *  execution and any dependent GPU work.
 */
typedef struct {
	const SDL_GPUTextureSamplerBinding *fragment_samplers;      /**< Borrowed sampler bindings. */
	uint32_t                            fragment_sampler_count; /**< Number of bindings. */
} vrx_sdlgpu_material_t;

/** @brief Private SDL allocations and frame state. */
typedef struct vrx_sdlgpu_state vrx_sdlgpu_state_t;

/** @brief Stateful SDL GPU frame backend.
 *
 *  Do not access its resources concurrently with begin, submission, or
 *  finalization. Producers may concurrently use `ring` and `transforms` after
 *  begin while obeying their own allocation contracts.
 */
typedef struct {
	vrx_sdlgpu_state_t             *state;                  /**< Private backend state. */
	vrx_resources_t                *resources;              /**< Portable registry owned by this backend. */
	SDL_GPUGraphicsPipeline *const *pipelines;              /**< Borrowed pipeline table. */
	size_t                          pipeline_count;         /**< Number of pipeline handles. */
	const vrx_sdlgpu_material_t    *materials;              /**< Borrowed material table. */
	size_t                          material_count;         /**< Number of material handles. */
	vrx_gring_allocator_t           ring;                   /**< Active frame staging allocator. */
	vrx_transforms_t                transforms;             /**< Transform allocation registry. */
	uint32_t                        max_instances_per_draw; /**< Positive device limit. May be lowered before frame begin. */
	uint64_t                        cpu_frame_ns;           /**< Begin through successful submission, including waits. */
	SDL_GPUTexture                 *offscreen_target;       /**< Optional borrowed test color target in swapchain format. */
} vrx_t2_sdlgpu_t;

/** @brief Create a backend and all dynamic per-frame SDL GPU resources.
 *
 *  The dynamic vertex, index, and storage buffers are frame-partitioned. The
 *  device and window remain caller-owned. @p limits must satisfy the
 *  ring capacity rules in @ref vrx_gring_allocator_init.
 *
 *  @param[out] backend Backend to initialize; it must be released with
 *  @ref vrx_t2_sdlgpu_fini.
 *  @param[in] device Existing initialized SDL GPU device.
 *  @param[in] window Claimed SDL window.
 *  @param[in] limits Copied per-slot capacities and request limit.
 *  @return true on success, false with SDL error state on failure.
 *  @note Setup path. Creates GPU resources and heap-backed metadata; never call
 *  this from a frame producer loop.
 */
bool vrx_t2_sdlgpu_init(vrx_t2_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, const vrx_frame_limits_t *limits);

/** @brief Import a borrowed SDL GPU buffer using its actual size and usage.
 *  Serialize with producers. Unregister with vrx_buffer_release and keep the
 *  native object alive until all referencing submissions have completed.
 *  @param[in,out] backend Initialized SDL backend.
 *  @param[in] buffer Borrowed GPU buffer on the same device.
 *  @param[in] desc Actual buffer description.
 *  @param[out] out Imported handle on success.
 *  @return False for invalid descriptors or registry exhaustion.
 */
bool vrx_t2_sdlgpu_import_buffer(vrx_t2_sdlgpu_t *backend, SDL_GPUBuffer *buffer,
const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/** @brief Begin a frame, waiting for slot reuse and mapping staging storage.
 *
 *  A previous fence may block this call. On success, producers may allocate
 *  through `ring` and `transforms` and write into returned CPU slices.
 *  The backend rotates the slot only after a successful submit sequence.
 *
 *  @param[in,out] backend Initialized, inactive backend.
 *  @return true on success, false with no active mapped frame on failure.
 *  @note Frame-boundary operation. Fence waits and mapping belong here; do not
 *  hide this call inside per-draw work.
 */
bool vrx_t2_sdlgpu_begin(vrx_t2_sdlgpu_t *backend);

/** @brief Abandon a mapped recording after producers join.
 *  @param[in,out] backend Active SDL backend.
 *  @return False when there is no active recording.
 */
bool vrx_t2_sdlgpu_cancel(vrx_t2_sdlgpu_t *backend);

/** @brief Cancel recording, wait for GPU completion and release owned storage.
 *  @param[in,out] backend Backend to finalize after joining producers.
 *  @return False if waiting failed. The backend retains storage for a retry.
 */
bool vrx_t2_sdlgpu_fini(vrx_t2_sdlgpu_t *backend);

/** @brief Validate, upload, replay, and submit one compiled frame.
 *
 *  With an offscreen target the backend renders there and skips acquisition.
 *  Keep it alive until GPU completion. The default target is the swapchain.
 *  Validation occurs while staging remains mapped and must complete before the
 *  transfer buffer is unmapped. The command list remains caller-owned and is
 *  not modified or retained. A validation failure leaves the frame mapped and
 *  active for correction or finalization. An SDL submission failure poisons the
 *  backend for later frames and requires finalization.
 *
 *  @param[in,out] backend Active backend.
 *  @param[in] list Compiled command list for the active frame.
 *  @return true when the frame command sequence was submitted and replayed
 *  successfully, false otherwise.
 *  @warning Frame-submit hot boundary, not a draw hot path. This performs full
 *  command validation, upload encoding, command recording, and SDL submission;
 *  call it once after all producers and compilation have completed.
 */
bool vrx_t2_sdlgpu_submit(vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list);
