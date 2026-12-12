#pragma once

/** @file
 *  @brief Ordered, backend-neutral frame command recording.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "vrx/vrx_gring.h"
#include "vrx/vrx_resource.h"

/** @brief Attachment load behavior. */
typedef enum {
	VRX_LOAD,    /**< Preserve existing contents. */
	VRX_CLEAR,   /**< Clear to the pass clear value. */
	VRX_DISCARD, /**< Previous contents are not needed. */
} vrx_load_op_t;

/** @brief Attachment store behavior. */
typedef enum {
	VRX_STORE,         /**< Preserve the pass output. */
	VRX_STORE_DISCARD, /**< Output is not needed after the pass. */
} vrx_store_op_t;

/** @brief Graphics shader stage. */
typedef enum {
	VRX_STAGE_VERTEX,  /**< Vertex shader. */
	VRX_STAGE_FRAGMENT /**< Fragment shader. */
} vrx_shader_stage_t;

/** @brief One color attachment and an optional depth attachment.
 *
 *  When @c swapchain is true, @c color must be a zero handle. Otherwise it
 *  identifies an offscreen color texture. Depth is present when its generation
 *  is nonzero.
 */
typedef struct {
	bool swapchain;               /**< Use the window swapchain as color target. */
	vrx_texture_handle_t color;   /**< Offscreen color target, or zero. */
	vrx_texture_handle_t depth;   /**< Optional depth target, or zero. */
	vrx_load_op_t color_load;     /**< Color load operation. */
	vrx_store_op_t color_store;   /**< Color store operation. */
	float clear_color[4];         /**< Color clear value. */
	vrx_load_op_t depth_load;     /**< Depth load operation when present. */
	vrx_store_op_t depth_store;   /**< Depth store operation when present. */
	float clear_depth;            /**< Depth clear value. */
} vrx_render_pass_desc_t;

/** @brief Private command storage. */
typedef struct vrx_recorded_command vrx_recorded_command_t;

/** @brief Fixed-capacity list of ordered commands and copied uniform bytes.
 *
 *  A list has one recording owner. Different lists can be recorded by
 *  different threads after the frame is begun. Do not mutate a list while it
 *  is being submitted.
 */
typedef struct {
	vrx_recorded_command_t *commands; /**< Owned command storage. */
	size_t count;                    /**< Recorded command count. */
	size_t capacity;                 /**< Command capacity. */
	uint8_t *data;                   /**< Owned copied uniform bytes. */
	size_t data_size;                /**< Used uniform bytes. */
	size_t data_capacity;            /**< Uniform byte capacity. */
	const vrx_gring_allocator_t *ring; /**< Frame whose staging is referenced. */
	uint64_t generation;             /**< Ring generation captured at reset. */
} vrx_commands_t;

/** @brief Allocate reusable command and uniform storage.
 *  @param[out] list Destination object.
 *  @param[in] max_commands Maximum commands in the list.
 *  @param[in] max_uniform_bytes Maximum copied uniform bytes.
 *  @return true on success, false for invalid sizes or allocation failure.
 */
bool vrx_commands_init(vrx_commands_t *list, size_t max_commands, size_t max_uniform_bytes);

/** @brief Begin recording for an active mapped frame.
 *  @param[in,out] list Initialized list.
 *  @param[in] ring Active frame staging ring.
 *  @return true on success, false for invalid frame state.
 */
bool vrx_commands_reset(vrx_commands_t *list, const vrx_gring_allocator_t *ring);

/** @brief Append another list recorded for the same frame.
 *
 *  Join both lists' producers before calling. Commands and copied uniform data
 *  are appended in source order without allocating. The destination is
 *  unchanged on failure.
 *  @param[in,out] list Destination list.
 *  @param[in] source Distinct source list for the same frame.
 *  @return true on success, false for invalid state or insufficient capacity.
 */
bool vrx_commands_append(vrx_commands_t *list, const vrx_commands_t *source);

/** @brief Release list storage.
 *  @param[in,out] list Initialized list.
 */
void vrx_commands_fini(vrx_commands_t *list);

/** @brief Record a transfer from frame staging into a buffer.
 *  @param[in,out] list Active command list.
 *  @param[in] destination Destination buffer.
 *  @param[in] destination_offset Destination byte offset.
 *  @param[in] source_offset Ring slice byte offset.
 *  @param[in] size Number of bytes to upload.
 *  @return true on success, false for invalid inputs or exhausted capacity.
 */
bool vrx_commands_upload(vrx_commands_t *list, vrx_buffer_handle_t destination, uint32_t destination_offset, uint32_t source_offset, uint32_t size);

/** @brief Record the beginning of a render pass.
 *  @param[in,out] list Active command list.
 *  @param[in] pass Pass attachment description, copied into the list.
 *  @return true on success, false for invalid inputs or exhausted capacity.
 */
bool vrx_commands_begin_render(vrx_commands_t *list, const vrx_render_pass_desc_t *pass);

/** @brief Record the end of a render pass.
 *  @param[in,out] list Active command list.
 *  @return true on success, false for exhausted capacity or invalid state.
 */
bool vrx_commands_end_render(vrx_commands_t *list);

/** @brief Record a graphics-pipeline binding.
 *  @param[in,out] list Active command list.
 *  @param[in] pipeline Index in the backend's borrowed pipeline table.
 *  @return true on success, false for exhausted capacity or invalid state.
 */
bool vrx_commands_bind_pipeline(vrx_commands_t *list, uint32_t pipeline);

/** @brief Record a vertex-buffer binding.
 *  @param[in,out] list Active command list.
 *  @param[in] slot Vertex input slot.
 *  @param[in] buffer Vertex buffer handle.
 *  @param[in] offset Buffer byte offset.
 *  @return true on success, false for exhausted capacity or invalid state.
 */
bool vrx_commands_bind_vertex(vrx_commands_t *list, uint32_t slot, vrx_buffer_handle_t buffer, uint32_t offset);

/** @brief Record an index-buffer binding.
 *  @param[in,out] list Active command list.
 *  @param[in] buffer Index buffer handle.
 *  @param[in] offset Buffer byte offset.
 *  @param[in] index_size Index width, 2 or 4 bytes.
 *  @return true on success, false for exhausted capacity or invalid state.
 */
bool vrx_commands_bind_index(vrx_commands_t *list, vrx_buffer_handle_t buffer, uint32_t offset, uint32_t index_size);

/** @brief Record a graphics storage-buffer binding.
 *  @param[in,out] list Active command list.
 *  @param[in] stage Shader stage.
 *  @param[in] slot Shader storage slot.
 *  @param[in] buffer Storage buffer handle.
 *  @return true on success, false for exhausted capacity or invalid state.
 */
bool vrx_commands_bind_storage(vrx_commands_t *list, vrx_shader_stage_t stage, uint32_t slot, vrx_buffer_handle_t buffer);

/** @brief Record a sampled-texture and sampler binding.
 *  @param[in,out] list Active command list.
 *  @param[in] stage Shader stage.
 *  @param[in] slot Shader sampler slot.
 *  @param[in] texture Sampled texture handle.
 *  @param[in] sampler Index in the backend's borrowed sampler table.
 *  @return true on success, false for exhausted capacity or invalid state.
 */
bool vrx_commands_bind_sampler(vrx_commands_t *list, vrx_shader_stage_t stage, uint32_t slot, vrx_texture_handle_t texture, uint32_t sampler);

/** @brief Copy and record one uniform block.
 *  @param[in,out] list Active command list.
 *  @param[in] stage Shader stage.
 *  @param[in] slot Uniform slot.
 *  @param[in] data Bytes copied into the list.
 *  @param[in] size Number of bytes to copy.
 *  @return true on success, false for invalid inputs or exhausted capacity.
 */
bool vrx_commands_uniform(vrx_commands_t *list, vrx_shader_stage_t stage, uint32_t slot, const void *data, uint32_t size);

/** @brief Record a non-indexed draw.
 *  @param[in,out] list Active command list.
 *  @param[in] count Vertex count.
 *  @param[in] instances Instance count.
 *  @param[in] first_vertex First vertex.
 *  @param[in] first_instance First instance.
 *  @return true on success, false for invalid inputs or exhausted capacity.
 */
bool vrx_commands_draw(vrx_commands_t *list, uint32_t count, uint32_t instances, uint32_t first_vertex, uint32_t first_instance);

/** @brief Record an indexed draw.
 *  @param[in,out] list Active command list.
 *  @param[in] count Index count.
 *  @param[in] instances Instance count.
 *  @param[in] first_index First index.
 *  @param[in] vertex_offset Signed vertex offset.
 *  @param[in] first_instance First instance.
 *  @return true on success, false for invalid inputs or exhausted capacity.
 */
bool vrx_commands_draw_indexed(vrx_commands_t *list, uint32_t count, uint32_t instances, uint32_t first_index, int32_t vertex_offset, uint32_t first_instance);
