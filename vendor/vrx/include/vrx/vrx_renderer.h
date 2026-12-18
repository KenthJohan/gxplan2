#pragma once
/** @file
 * @brief Renderer-owned recording, compilation and SDL submission.
 */
#include "vrx/vrx_frame.h"
#include "vrx/vrx_t2_sdlgpu.h"

/** @brief Stable owner of one recording and its outstanding submissions. */
typedef struct vrx_renderer vrx_renderer_t;

/** @brief Setup options. Zero capacity fields select the documented defaults. */
typedef struct {
	SDL_Window           *window;                 /**< Application window. */
	SDL_GPUDevice        *device;                 /**< Borrow with claimed window or leave null to create and claim. */
	SDL_GPUShaderFormat   formats;                /**< New device shader formats. Defaults to SPIR-V. */
	const char           *driver;                 /**< Optional new device driver. */
	bool                  debug;                  /**< Request new device debugging. */
	SDL_GPUTexture       *offscreen_target;       /**< Optional borrowed color target on the supplied device. */
	vrx_frame_limits_t    limits;                 /**< Per-slot budgets. */
	vrx_encoder_desc_t    encoders;               /**< Worker count and per-worker budgets. */
	uint32_t              max_instances_per_draw; /**< Zero selects UINT32_MAX. */
	vrx_compile_mode_t    mode;                   /**< Optimized by default. */
	const vrx_executor_t *executor;               /**< Optional borrowed synchronous executor. */
} vrx_renderer_desc_t;

/** @brief Measurements valid until next begin or compile. */
typedef struct {
	vrx_compile_stats_t compile;       /**< Successful compilation counters. */
	size_t              command_bytes; /**< Occupied T2 bytes. */
	uint64_t            cpu_frame_ns;  /**< Begin through submission including slot wait. */
} vrx_renderer_stats_t;

/** @brief Setup. Initialize a renderer and its backend.
 * @param desc Configuration copied at creation except borrowed objects.
 * @return Renderer or NULL with SDL error.
 */
vrx_renderer_t *vrx_renderer_create(const vrx_renderer_desc_t *desc);

/** @brief Teardown. Cancel, drain and free all owned resources.
 * @param renderer Renderer or NULL.
 * @return False on failed wait. Retry with the same renderer.
 */
bool vrx_renderer_destroy(vrx_renderer_t *renderer);

/** @brief Setup. Access the device for application assets.
 * @param renderer Live renderer.
 * @return Borrowed device.
 */
SDL_GPUDevice *vrx_renderer_device(vrx_renderer_t *renderer);

/** @brief Setup. Create persistent storage between frames.
 * @param renderer Live renderer.
 * @param desc Buffer description.
 * @param data Optional initial GPU bytes covering the entire buffer.
 * @param out New buffer handle.
 * @return False on failure. No handle is published.
 */
bool vrx_renderer_buffer(vrx_renderer_t *renderer, const vrx_buffer_desc_t *desc, const void *data, vrx_buffer_handle_t *out);

/** @brief Setup. Register borrowed GPU storage through completion.
 * @param renderer Live renderer.
 * @param native Borrowed native buffer.
 * @param desc Actual size and usage.
 * @param out New handle.
 * @return False on invalid descriptor or exhaustion.
 */
bool vrx_renderer_import_buffer(vrx_renderer_t *renderer, SDL_GPUBuffer *native, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/** @brief Setup. Create an owned pipeline.
 * @param renderer Live renderer.
 * @param info Application pipeline description.
 * @param out New handle.
 * @return False on exhaustion or creation failure.
 */
bool vrx_renderer_pipeline(vrx_renderer_t *renderer, const SDL_GPUGraphicsPipelineCreateInfo *info, vrx_pipeline_handle_t *out);

/** @brief Setup. Copy a material and borrow its textures and samplers through completion.
 * @param renderer Live renderer.
 * @param desc Fragment bindings.
 * @param out New handle.
 * @return False on invalid input or exhaustion.
 */
bool vrx_renderer_material(vrx_renderer_t *renderer, const vrx_sdlgpu_material_t *desc, vrx_material_handle_t *out);

/** @brief Invalidate a buffer after joining workers. Recorded draws retain it.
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

/** @brief Get one exclusive recording worker.
 * @param renderer Live renderer.
 * @param worker Zero-based worker index.
 * @return Encoder valid only for this recording generation.
 */
vrx_encoder_t vrx_renderer_encoder(vrx_renderer_t *renderer, size_t worker);

/** @brief Hot path. Reserve consecutive matrices.
 * @param renderer Live renderer.
 * @param count Number of matrices.
 * @param out Writable span and destination.
 * @return False on invalid input or exhaustion.
 */
bool vrx_renderer_transforms(vrx_renderer_t *renderer, uint32_t count, vrx_gring_slice_t *out);

/** @brief Hot path. Reserve a dynamic slice.
 * @param renderer Live renderer.
 * @param usage One GPU usage.
 * @param bytes Useful byte count.
 * @param alignment Power of two through 256.
 * @param out Writable span and destination.
 * @return False on invalid input or exhaustion.
 */
bool vrx_renderer_alloc(vrx_renderer_t *renderer, vrx_buffer_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *out);

/** @brief Frame boundary. Seal and compile joined inputs.
 * @param renderer Live renderer.
 * @return False on failure. Retry sealed inputs or cancel.
 */
bool vrx_renderer_compile(vrx_renderer_t *renderer);

/** @brief Frame boundary. Submit compiled commands.
 * @param renderer Live renderer.
 * @return False on failure. Validation failure retains the mapping.
 */
bool vrx_renderer_submit(vrx_renderer_t *renderer);

/** @brief Frame boundary. Compile and submit joined inputs, cancelling on failure.
 * @param renderer Live renderer.
 * @return True on successful submission.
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
