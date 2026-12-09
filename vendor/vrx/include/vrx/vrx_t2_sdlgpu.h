#pragma once

/** @file
 *  @brief SDL GPU backend for compiled Tier-2 command lists.
 *
 *  The caller creates and owns the SDL device/window, graphics pipelines,
 *  materials, sampler bindings, and registered static buffers. The backend
 *  owns its three dynamic GPU buffers, transfer buffers, fences, and transform
 *  coverage map. All caller-owned referenced resources must outlive use and GPU
 *  completion of submissions that reference them.
 */

#include "vrx/vrx_gring.h"
#include "vrx/vrx_t2.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

/** @brief Maximum number of dynamic and registered buffer handles. */
#define VRX_MAX_GPU_BUFFERS 32

/** @brief Fragment sampler bindings for one material.
 *
 *  The backend borrows the sampler binding array. It must remain valid through
 *  execution and any dependent GPU work.
 */
typedef struct {
	const SDL_GPUTextureSamplerBinding *fragment_samplers;       /**< Borrowed sampler bindings. */
	uint32_t                            fragment_sampler_count;  /**< Number of bindings. */
} vrx_sdlgpu_material_t;

/** @brief Registered buffer metadata used for validation and binding. */
typedef struct {
	SDL_GPUBuffer          *buffer;     /**< Dynamic backend-owned or registered caller-owned buffer. */
	uint32_t                size;       /**< Valid byte size. */
	SDL_GPUBufferUsageFlags usage;      /**< Allowed SDL buffer usage. */
	uint8_t                 index_size; /**< 2 or 4 for index buffers, otherwise 0. */
} vrx_sdlgpu_buffer_t;

/** @brief Stateful SDL GPU frame backend.
 *
 *  Do not access its resources concurrently with begin, submission, or
 *  finalization. Producers may concurrently use `ring` and `transforms` after
 *  begin while obeying their own allocation contracts.
 */
typedef struct {
	SDL_GPUDevice                  *device;       /**< Borrowed caller-owned device. */
	SDL_Window                     *window;       /**< Borrowed caller-owned window. */
	SDL_GPUGraphicsPipeline *const *pipelines;    /**< Borrowed pipeline table. */
	size_t                          pipeline_count; /**< Number of pipeline handles. */
	const vrx_sdlgpu_material_t    *materials;     /**< Borrowed material table. */
	size_t                          material_count; /**< Number of material handles. */
	SDL_FColor                      clear_color;    /**< Frame's render-pass clear color. */
	vrx_sdlgpu_buffer_t             buffers[VRX_MAX_GPU_BUFFERS]; /**< Dynamic and static handles. */
	vrx_gring_allocator_t           ring;       /**< Active frame staging allocator. */
	vrx_transforms_t                transforms; /**< Transform allocation registry. */
	SDL_GPUTransferBuffer          *transfers[VRX_FRAMES_IN_FLIGHT]; /**< Per-slot uploads. */
	SDL_GPUFence                   *fences[VRX_FRAMES_IN_FLIGHT];    /**< Per-slot completion fences. */
	uint32_t                        frame_index; /**< Slot selected for begin or submit. */
	bool                            frame_active; /**< A transfer buffer is currently mapped. */
	bool                            submission_failed; /**< Fatal submission state. */
} vrx_t2_sdlgpu_t;

/** @brief Create a backend and all dynamic per-frame SDL GPU resources.
 *
 *  The dynamic vertex, index, and storage buffers are frame-partitioned. The
 *  device and window remain caller-owned. @p bytes_per_frame must satisfy the
 *  ring capacity rules in @ref vrx_gring_allocator_init.
 *
 *  @param[out] backend Backend to initialize; it must be released with
 *  @ref vrx_t2_sdlgpu_fini.
 *  @param[in] device Existing initialized SDL GPU device.
 *  @param[in] window Claimed SDL window.
 *  @param[in] bytes_per_frame Capacity of each frame slot and transfer buffer.
 *  @return true on success, false with SDL error state on failure.
 *  @note Setup path. Creates GPU resources and heap-backed metadata; never call
 *  this from a frame producer loop.
 */
bool vrx_t2_sdlgpu_init(vrx_t2_sdlgpu_t *backend, SDL_GPUDevice *device, SDL_Window *window, uint32_t bytes_per_frame);

/** @brief Register a caller-owned static vertex or index buffer.
 *
 *  Handles below @c VRX_DYNAMIC_BUFFER_COUNT are reserved. A handle accepts
 *  either vertex or index usage, never both; index buffers require an element
 *  size of 2 or 4, while vertex buffers require 0. Registration does not create,
 *  retain, release, or otherwise transfer ownership of the SDL buffer.
 *
 *  @param[in,out] backend Initialized backend.
 *  @param[in] handle Static handle in `[VRX_DYNAMIC_BUFFER_COUNT,
 *  VRX_MAX_GPU_BUFFERS)`.
 *  @param[in] buffer Caller-owned SDL GPU buffer.
 *  @param[in] size Usable buffer size in bytes.
 *  @param[in] usage Vertex-only or index-only SDL usage.
 *  @param[in] index_size Index width in bytes, or zero for vertex buffers.
 *  @return true on success, false with SDL error state on invalid or duplicate
 *  registration.
 *  @note Setup path. Complete all registrations before recording frames; this
 *  function must not be on the per-frame producer hot path.
 */
bool vrx_t2_sdlgpu_register_buffer(vrx_t2_sdlgpu_t *backend, uint16_t handle, SDL_GPUBuffer *buffer, uint32_t size, SDL_GPUBufferUsageFlags usage, uint8_t index_size);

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

/** @brief Release all backend-owned SDL resources and zero the object.
 *
 *  Registered static buffers, pipelines, materials, the device, and the window
 *  are not released by VRX.
 *
 *  @param[in,out] backend Backend to finalize.
 *  @note Teardown path. No frame, producer, or replay may be active.
 */
void vrx_t2_sdlgpu_fini(vrx_t2_sdlgpu_t *backend);

/** @brief Validate, upload, replay, and submit one compiled frame.
 *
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
 *  call it once after all producers, sorting, and compilation have completed.
 */
bool vrx_t2_sdlgpu_submit(vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list);

/** @brief Replay a compiled list into caller-provided SDL GPU submission state.
 *
 *  The function replays copy and render passes into the supplied command
 *  buffer, targeting @p swapchain and using the active frame transfer buffer.
 *  The caller must supply an unmodified list compiled from this active frame,
 *  ensure its references are valid, pad and unmap staging, and set
 *  `ring.mapped_base` to NULL before replay. Unlike submit, replay does not
 *  perform full frame validation or pad staging. It
 *  does not acquire a swapchain, submit commands, or consume fences.
 *
 *  @param[in] backend Backend containing validated bindings and borrowed
 *  pipeline/material tables.
 *  @param[in] commands Active SDL GPU command buffer.
 *  @param[in] swapchain Acquired color target for this command sequence.
 *  @param[in] list Compiled list to replay.
 *  @return true on complete valid replay, false with SDL error state otherwise.
 *  @warning Backend replay hot path. Cost scales with encoded operations and SDL
 *  calls; keep incidental validation and per-draw work in compilation where
 *  possible, and never call it concurrently on shared mutable backend state.
 */
bool vrx_t2_sdlgpu_execute(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands, SDL_GPUTexture *swapchain, const vrx_t2cmd_list_t *list);
