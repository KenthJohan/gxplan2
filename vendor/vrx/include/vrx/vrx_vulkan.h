#pragma once
/** @file
 * @brief Native Vulkan setup, bindings and offscreen targets.
 */
#include "vrx/vrx_renderer.h"
#include <vulkan/vulkan.h>
#include <SDL3/SDL_video.h>

/** @brief Vulkan 1.3 device with dynamic rendering enabled. */
typedef struct {
	VkPhysicalDevice physical; /**< Physical device. */
	VkDevice         device;   /**< Logical device. */
	uint32_t         family;   /**< Graphics family with queue zero. */
} vrx_vulkan_device_t;

/** @brief Single-sample RGBA8 UNORM color attachment and transfer source. */
typedef struct {
	VkExtent2D  extent; /**< Positive offscreen dimensions. */
	VkImage     image;  /**< Optional borrowed image. */
	VkImageView view;   /**< Matching 2D color view. */
} vrx_vulkan_target_t;

/** @brief Native handles valid for the backend lifetime. */
typedef struct {
	vrx_vulkan_device_t gpu;    /**< Device and graphics family. */
	vrx_vulkan_target_t target; /**< Offscreen image or zero for presentation. */
} vrx_vulkan_context_t;

/** @brief Choose either window presentation or an offscreen extent. */
typedef struct {
	vrx_renderer_desc_t  renderer; /**< Shared limits and managed compiler settings. */
	SDL_Window          *window;   /**< Borrowed SDL_WINDOW_VULKAN window. */
	vrx_vulkan_context_t context;  /**< Offscreen settings and optional borrowed device. */
	bool                 debug;    /**< Enable validation on new instances. */
} vrx_vulkan_desc_t;

/** @brief Triangle-list pipeline using the VRX descriptor conventions. */
typedef struct {
	const uint32_t                          *vertex;          /**< Vertex SPIR-V. */
	size_t                                   vertex_bytes;    /**< Vertex code size. */
	const uint32_t                          *fragment;        /**< Fragment SPIR-V. */
	size_t                                   fragment_bytes;  /**< Fragment code size. */
	const VkVertexInputAttributeDescription *attributes;      /**< Binding zero attributes. */
	uint32_t                                 attribute_count; /**< Number of vertex attributes. */
	uint32_t                                 stride;          /**< Vertex byte stride. */
	uint32_t                                 samplers;        /**< Number of fragment samplers. */
	vrx_layout_t                             instances;       /**< Indexed layout or all zero for arrays. */
} vrx_vulkan_pipeline_desc_t;

/** @brief Borrowed pipeline and its input contract. */
typedef struct {
	VkPipeline   pipeline;  /**< Pipeline built for this backend. */
	uint32_t     stride;    /**< Vertex byte stride. */
	uint32_t     samplers;  /**< Fragment sampler count. */
	vrx_layout_t instances; /**< Indexed layout or all zero for arrays. */
} vrx_vulkan_pipeline_t;

/** @brief Immutable shader-readable texture and sampler pair. */
typedef struct {
	VkImageView view;    /**< Borrowed sampled view. */
	VkSampler   sampler; /**< Borrowed sampler. */
} vrx_vulkan_pair_t;

/** @brief Fragment sampler slots in binding order. */
typedef struct {
	const vrx_vulkan_pair_t  *pairs; /**< Copied for managed registration. */
	uint32_t                  count; /**< Number of pairs. */
	const vrx_texture_view_t *views; /**< Optional parallel portable views. Required for logical sampling. */
} vrx_vulkan_material_t;

/** @brief Borrowed explicit tables, immutable from begin through submit. */
typedef struct {
	const vrx_vulkan_pipeline_t *pipelines;      /**< Pipeline entries. */
	size_t                       pipeline_count; /**< Pipeline count. */
	const vrx_vulkan_material_t *materials;      /**< Material entries. */
	size_t                       material_count; /**< Material count. */
} vrx_vulkan_views_t;

/** @brief Open a managed renderer.
 * @param desc Device and renderer settings.
 * @return Renderer or NULL with SDL error.
 */
vrx_renderer_t *vrx_vulkan_create(const vrx_vulkan_desc_t *desc);

/** @brief Register a compatible SDL_WINDOW_VULKAN window on the same queue between frames.
 * @param renderer Windowed renderer on this backend.
 * @param window Borrow until successful target release or renderer destruction.
 * @param out New target identity on success.
 * @return False on incompatible window, active frame or exhaustion.
 */
bool vrx_vulkan_register_window(vrx_renderer_t *renderer, SDL_Window *window, vrx_target_handle_t *out);

/** @brief Access managed native handles.
 * @param renderer Native renderer.
 * @return Borrowed context or NULL on backend mismatch.
 */
const vrx_vulkan_context_t *vrx_vulkan_context(vrx_renderer_t *renderer);
/** @brief Register an owned pipeline.
 * @param renderer Native renderer.
 * @param desc Pipeline description.
 * @param out New handle.
 * @return True on success.
 */
bool vrx_vulkan_pipeline(vrx_renderer_t *renderer, const vrx_vulkan_pipeline_desc_t *desc, vrx_pipeline_handle_t *out);
/** @brief Copy material bindings.
 * @param renderer Native renderer.
 * @param desc Borrowed pairs.
 * @param out New handle.
 * @return True on success.
 */
bool vrx_vulkan_material(vrx_renderer_t *renderer, const vrx_vulkan_material_t *desc, vrx_material_handle_t *out);
/** @brief Register borrowed storage.
 * @param renderer Native renderer.
 * @param buffer Borrowed GPU buffer.
 * @param desc Actual size and graphics usage. Supply native transfer usage for scheduled copy operands.
 * @param out New handle.
 * @return True on success.
 */
bool vrx_vulkan_import_buffer(vrx_renderer_t *renderer, VkBuffer buffer, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);
/** @brief Initialize explicit execution.
 * @param backend Caller-owned backend.
 * @param desc Device settings and explicit limits.
 * @return True on success.
 */
bool vrx_vulkan_init(vrx_backend_t *backend, const vrx_vulkan_desc_t *desc);
/** @brief Configure explicit tables between frames.
 * @param backend Native backend.
 * @return Borrowed views or NULL on mismatch.
 */
vrx_vulkan_views_t *vrx_vulkan_views(vrx_backend_t *backend);
/** @brief Access explicit native handles.
 * @param backend Native backend.
 * @return Borrowed context or NULL on mismatch.
 */
const vrx_vulkan_context_t *vrx_vulkan_backend_context(vrx_backend_t *backend);
/** @brief Build a caller-owned pipeline for explicit views.
 * @param backend Native backend.
 * @param desc Pipeline description.
 * @param out Caller-owned pipeline.
 * @return True on success.
 */
bool vrx_vulkan_build_pipeline(vrx_backend_t *backend, const vrx_vulkan_pipeline_desc_t *desc, vrx_vulkan_pipeline_t *out);
/** @brief Register explicit borrowed storage.
 * @param backend Native backend.
 * @param buffer Borrowed GPU buffer.
 * @param desc Actual size and graphics usage. Supply native transfer usage for scheduled copy operands.
 * @param out New handle.
 * @return True on success.
 */
bool vrx_vulkan_backend_import_buffer(vrx_backend_t *backend, VkBuffer buffer, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/** @brief Native graph output borrowed through the next reuse of its frame slot. */
typedef struct {
	VkBuffer buffer; /**< Exported buffer or zero. */
	VkImage  image;  /**< Exported color image or zero. */
} vrx_vulkan_output_t;

/** @brief Inspect a submitted output. Complete outside access before slot reuse.
 * @param key Output captured during plan recording.
 * @return Borrowed object or zero if unavailable.
 */
vrx_vulkan_output_t vrx_vulkan_output(vrx_output_t key);
