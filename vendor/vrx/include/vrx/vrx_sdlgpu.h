#pragma once

/** @file
 *  @brief SDL GPU backend for ordered VRX commands.
 *
 *  The caller owns the SDL device, optional window, graphics pipelines,
 *  samplers, and imported resources. These objects must remain alive through
 *  completion of submitted work referencing them.
 */

#include "vrx/vrx_cmd.h"
#include "vrx/vrx_pipeline.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

/** @brief Private resource table implementation. */
typedef struct vrx_sdlgpu_resources vrx_sdlgpu_resources_t;

/** @brief Borrowed pipeline and its attachment formats.
 *
 *  The caller supplies metadata matching the SDL pipeline and keeps it alive
 *  through GPU completion. Requirements are supplied in a separate shared
 *  table with the same indices.
 */
typedef struct {
	SDL_GPUGraphicsPipeline *pipeline; /**< Borrowed graphics pipeline. */
	SDL_GPUTextureFormat color_format; /**< Single color attachment format. */
	SDL_GPUTextureFormat depth_format; /**< Depth format, or INVALID when absent. */
} vrx_sdlgpu_pipeline_t;

/** @brief Stateful SDL GPU frame backend.
 *
 *  Resource management, frame lifecycle, and submission require exclusive
 *  access. After begin, producers may concurrently allocate from `ring`; each
 *  command list has one recording owner. Join producers before submission.
 */
typedef struct {
	SDL_GPUDevice                  *device; /**< Borrowed caller-owned device. */
	vrx_gring_allocator_t           ring; /**< Active frame staging allocator. */
	SDL_GPUTransferBuffer          *transfers[VRX_FRAMES_IN_FLIGHT]; /**< Per-slot uploads. */
	SDL_GPUFence                   *fences[VRX_FRAMES_IN_FLIGHT]; /**< Per-slot completion fences. */
	uint32_t                        frame_index; /**< Current frame slot. */
	bool                            frame_active; /**< A transfer buffer is mapped. */
	bool                            backend_failed; /**< Fatal SDL failure state. */
	vrx_sdlgpu_resources_t         *resources; /**< Owned and imported resources. */
	const vrx_sdlgpu_pipeline_t    *graphics_pipelines; /**< Borrowed pipeline table. */
	const vrx_pipeline_requirements_t *graphics_requirements; /**< Borrowed requirements with matching indices. */
	size_t                          graphics_pipeline_count; /**< Number of pipeline entries. */
	SDL_GPUSampler *const          *samplers; /**< Borrowed sampler table. */
	size_t                          sampler_count; /**< Number of sampler entries. */
} vrx_sdlgpu_t;

/** @brief Create the backend's per-frame upload resources.
 *  @param[out] backend Backend to initialize and later finalize.
 *  @param[in] device Existing initialized SDL GPU device.
 *  @param[in] bytes_per_frame Capacity of each frame staging buffer.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_init(vrx_sdlgpu_t *backend, SDL_GPUDevice *device, uint32_t bytes_per_frame);

/** @brief Register a borrowed window claimed by this device.
 *
 *  All registered windows must be created on the submitting thread. Keep each
 *  window claimed and alive until all dependent submissions have completed.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] window Caller-owned claimed SDL window.
 *  @param[out] handle Receives its swapchain handle.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_swapchain_register(vrx_sdlgpu_t *backend, SDL_Window *window, vrx_swapchain_handle_t *handle);

/** @brief Invalidate a swapchain handle without releasing its borrowed window.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] handle Live swapchain handle.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_swapchain_unregister(vrx_sdlgpu_t *backend, vrx_swapchain_handle_t handle);

/** @brief Wait for a frame slot and map its staging storage.
 *  @param[in,out] backend Initialized inactive backend.
 *  @return true on success; SDL failures poison the backend until finalization.
 */
bool vrx_sdlgpu_begin(vrx_sdlgpu_t *backend);

/** @brief Discard an active frame without submitting its commands.
 *
 *  Join all producers before aborting. Previously returned staging slices and
 *  command lists become invalid. The same slot is selected for the next begin.
 *  @param[in,out] backend Active backend.
 *  @return true on success, false with SDL error state for invalid state.
 */
bool vrx_sdlgpu_abort(vrx_sdlgpu_t *backend);

/** @brief Finalize the backend and release its resources.
 *
 *  SDL defers destruction of owned resources used by submitted GPU work.
 *  Borrowed imports, pipelines, samplers, the device and window are not freed.
 *  @param[in,out] backend Backend to finalize; no producer may be active.
 */
void vrx_sdlgpu_fini(vrx_sdlgpu_t *backend);

/** @brief Create a VRX-owned buffer.
 *  SDL creation failures poison the backend until finalization.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] desc Buffer size and usage.
 *  @param[out] handle Receives the new handle on success.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_buffer_create(vrx_sdlgpu_t *backend, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *handle);

/** @brief Import a caller-owned buffer.
 *
 *  The description must match the SDL object. Keep it alive until all
 *  submitted GPU work referencing it has completed.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] buffer Caller-owned SDL buffer.
 *  @param[in] desc Buffer size and usage.
 *  @param[out] handle Receives the new handle on success.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_buffer_import(vrx_sdlgpu_t *backend, SDL_GPUBuffer *buffer, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *handle);

/** @brief Create a VRX-owned texture.
 *  SDL creation failures poison the backend until finalization.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] desc Texture dimensions, format and usage.
 *  @param[out] handle Receives the new handle on success.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_texture_create(vrx_sdlgpu_t *backend, const vrx_texture_desc_t *desc, vrx_texture_handle_t *handle);

/** @brief Import a caller-owned texture.
 *
 *  The description must match the SDL object. Keep it alive until all
 *  submitted GPU work referencing it has completed.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] texture Caller-owned SDL texture.
 *  @param[in] desc Texture dimensions, format and usage.
 *  @param[out] handle Receives the new handle on success.
 *  @return true on success, false with SDL error state on failure.
 */
bool vrx_sdlgpu_texture_import(vrx_sdlgpu_t *backend, SDL_GPUTexture *texture, const vrx_texture_desc_t *desc, vrx_texture_handle_t *handle);

/** @brief Retire a buffer handle and eventually release an owned buffer.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] handle Live buffer handle.
 *  @return true on success, false with SDL error state for an invalid handle.
 */
bool vrx_sdlgpu_buffer_destroy(vrx_sdlgpu_t *backend, vrx_buffer_handle_t handle);

/** @brief Retire a texture handle and eventually release an owned texture.
 *  @param[in,out] backend Initialized inactive backend.
 *  @param[in] handle Live texture handle.
 *  @return true on success, false with SDL error state for an invalid handle.
 */
bool vrx_sdlgpu_texture_destroy(vrx_sdlgpu_t *backend, vrx_texture_handle_t handle);

/** @brief Validate and submit an ordered low-level command list.
 *
 *  Finish all staging writes before submitting; the list and its resources
 *  must not change during submission. Validation failure leaves the frame
 *  active for correction or abort. SDL failure requires finalization. If the
 *  swapchain is unavailable, only its render passes are skipped. A
 *  swapchain/depth extent mismatch submits an empty command buffer to release
 *  acquired swapchain images before reporting failure.
 *
 *  @param[in,out] backend Active backend.
 *  @param[in] list Ordered commands for the active frame.
 *  @return true on successful submission, false with SDL error state otherwise.
 */
bool vrx_sdlgpu_submit_commands(vrx_sdlgpu_t *backend, const vrx_commands_t *list);
