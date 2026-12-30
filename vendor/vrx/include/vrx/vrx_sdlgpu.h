#pragma once
/** @file
 * @brief SDL GPU device setup, resource registration and explicit binding views.
 */
#include "vrx/vrx_renderer.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

/** @brief SDL setup with independent portable renderer settings. */
typedef struct {
	vrx_renderer_desc_t renderer;                /**< Shared budgets and compilation policy. */
	SDL_Window         *window;                  /**< Application window. */
	SDL_GPUDevice      *device;                  /**< Borrow with claimed window or leave null to create and claim. */
	SDL_GPUShaderFormat formats;                 /**< New device shader formats. Defaults to SPIR-V. */
	const char         *driver;                  /**< Optional new device driver. */
	bool                debug;                   /**< Request new device debugging. */
	SDL_GPUTexture     *offscreen_target;        /**< Optional borrowed color target on the supplied device. */
	bool                indirect_first_instance; /**< Borrowed Vulkan device has drawIndirectFirstInstance enabled. */
} vrx_sdlgpu_desc_t;

/** @brief Fragment sampler bindings for one material.
 *
 *  Explicit views borrow the array through submission. Managed registration
 *  copies it. Both paths borrow the native objects through completion.
 */
typedef struct {
	const SDL_GPUTextureSamplerBinding *fragment_samplers;      /**< Borrowed sampler bindings. */
	uint32_t                            fragment_sampler_count; /**< Number of bindings. */
	const vrx_texture_view_t           *views;                  /**< Optional parallel portable views. Required for logical sampling. */
} vrx_sdlgpu_material_t;

/** @brief Native pipeline and application shader contract. */
typedef struct {
	SDL_GPUGraphicsPipeline *pipeline;  /**< Borrowed native object. */
	vrx_layout_t             instances; /**< Indexed layout or all zero for arrays. */
} vrx_sdlgpu_pipeline_t;

/** @brief Borrowed explicit tables and target, configured between frames. */
typedef struct {
	const vrx_sdlgpu_pipeline_t *pipelines;        /**< Borrowed pipeline table. */
	size_t                       pipeline_count;   /**< Number of pipeline handles. */
	const vrx_sdlgpu_material_t *materials;        /**< Borrowed material table. */
	size_t                       material_count;   /**< Number of material handles. */
	SDL_GPUTexture              *offscreen_target; /**< Optional borrowed color target matching the pipeline. */
} vrx_sdlgpu_views_t;

/** @brief Setup. Open the SDL backend and create a managed renderer.
 * @param desc Configuration copied except borrowed objects.
 * @return Renderer or NULL with SDL error.
 */
vrx_renderer_t *vrx_sdlgpu_create(const vrx_sdlgpu_desc_t *desc);

/** @brief Claim an unclaimed SDL window matching the original format between frames.
 * @param renderer Windowed renderer on this backend.
 * @param window Borrow until successful target release or renderer destruction.
 * @param out New target identity on success.
 * @return False on incompatible window, active frame or exhaustion.
 */
bool vrx_sdlgpu_register_window(vrx_renderer_t *renderer, SDL_Window *window, vrx_target_handle_t *out);

/** @brief Setup. Access the device for application assets.
 * @param renderer Live renderer.
 * @return Borrowed device.
 */
SDL_GPUDevice *vrx_sdlgpu_device(vrx_renderer_t *renderer);

/** @brief Setup. Register borrowed GPU storage through completion.
 * @param renderer Live renderer.
 * @param native Borrowed native buffer.
 * @param desc Actual size and usage.
 * @param out New handle.
 * @return False on invalid descriptor or exhaustion.
 */
bool vrx_sdlgpu_import_buffer(vrx_renderer_t *renderer, SDL_GPUBuffer *native, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/** @brief Setup. Create an owned pipeline.
 * @param renderer Live renderer.
 * @param info Application pipeline description.
 * @param instances Indexed layout or all zero for arrays.
 * @param out New handle.
 * @return False on exhaustion or creation failure.
 */
bool vrx_sdlgpu_pipeline(vrx_renderer_t *renderer, const SDL_GPUGraphicsPipelineCreateInfo *info, vrx_layout_t instances, vrx_pipeline_handle_t *out);

/** @brief Setup. Copy a material and borrow its textures and samplers through completion.
 * @param renderer Live renderer.
 * @param desc Fragment bindings.
 * @param out New handle.
 * @return False on invalid input or exhaustion.
 */
bool vrx_sdlgpu_material(vrx_renderer_t *renderer, const vrx_sdlgpu_material_t *desc, vrx_material_handle_t *out);

/** @brief Create a backend and all dynamic per-frame SDL GPU resources.
 *
 *  The dynamic vertex, index, and storage buffers are frame-partitioned. The
 *  device and window remain caller-owned. @p limits must satisfy the
 *  ring capacity rules in @ref vrx_gring_allocator_init.
 *
 *  @param[out] backend Backend to initialize; it must be released with
 *  @ref vrx_backend_fini.
 *  @param[in] device Existing initialized SDL GPU device.
 *  @param[in] window Claimed SDL window.
 *  @param[in] limits Copied per-slot capacities and request limit.
 *  @return true on success, false with SDL error state on failure.
 *  @note Setup path. Creates GPU resources and heap-backed metadata; never call
 *  this from a frame producer loop.
 */
bool vrx_sdlgpu_init(vrx_backend_t *backend, SDL_GPUDevice *device, SDL_Window *window, const vrx_frame_limits_t *limits);

/** @brief Import a borrowed SDL GPU buffer using its actual size and usage.
 *  Serialize with producers. Unregister with vrx_buffer_release and keep the
 *  native object alive until all referencing submissions have completed.
 *  @param[in,out] backend Initialized SDL backend.
 *  @param[in] buffer Borrowed GPU buffer on the same device.
 *  @param[in] desc Actual buffer description.
 *  @param[out] out Imported handle on success.
 *  @return False for invalid descriptors or registry exhaustion.
 */
bool vrx_sdlgpu_backend_import_buffer(vrx_backend_t *backend, SDL_GPUBuffer *buffer,
const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/** @brief Configure explicit bindings before begin. Keep native objects alive through completion.
 * @param backend Explicit SDL backend.
 * @return Mutable views or NULL with SDL error for a different backend.
 */
vrx_sdlgpu_views_t *vrx_sdlgpu_views(vrx_backend_t *backend);

/** @brief Native graph output borrowed through the next reuse of its frame slot. */
typedef struct {
	SDL_GPUBuffer  *buffer; /**< Exported buffer or zero. */
	SDL_GPUTexture *image;  /**< Exported color image or zero. */
} vrx_sdlgpu_output_t;

/** @brief Inspect a submitted output. Complete outside access before slot reuse.
 * @param key Output captured during plan recording.
 * @return Borrowed object or zero if unavailable.
 */
vrx_sdlgpu_output_t vrx_sdlgpu_output(vrx_output_t key);
