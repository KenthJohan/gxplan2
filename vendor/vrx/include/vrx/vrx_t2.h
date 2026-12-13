#pragma once

/** @file
 *  @brief Optional pass-local collection of self-contained graphics draws.
 */

#include "vrx/vrx_cmd.h"
#include "vrx/vrx_pipeline.h"

/** @brief One vertex binding in a draw packet. */
typedef struct {
	uint32_t slot; /**< Vertex buffer slot. */
	vrx_buffer_handle_t buffer; /**< Vertex buffer. */
	uint32_t offset; /**< Byte offset. */
} vrx_t2_vertex_t;

/** @brief One storage-buffer binding in a draw packet. */
typedef struct {
	vrx_shader_stage_t stage; /**< Shader stage. */
	uint32_t slot; /**< Storage slot. */
	vrx_buffer_handle_t buffer; /**< Storage buffer. */
} vrx_t2_storage_t;

/** @brief One sampled texture and sampler in a draw packet. */
typedef struct {
	vrx_shader_stage_t stage; /**< Shader stage. */
	uint32_t slot; /**< Sampler slot. */
	vrx_texture_handle_t texture; /**< Sampled texture. */
	uint32_t sampler; /**< Sampler table index. */
} vrx_t2_sampler_t;

/** @brief Uniform bytes copied when a packet is recorded. */
typedef struct {
	vrx_shader_stage_t stage; /**< Shader stage. */
	uint32_t slot; /**< Uniform slot. */
	const void *data; /**< Source bytes copied during recording. */
	uint32_t size; /**< Number of bytes. */
} vrx_t2_uniform_t;

/** @brief A complete draw for one caller-defined pass.
 *
 *  Each required pipeline binding must be specified on every packet. Keys
 *  sort ascending within the pass. Array and uniform data are copied during
 *  recording; referenced GPU resources retain their existing lifetimes.
 */
typedef struct {
	uint32_t pass; /**< Caller-defined pass ID. */
	uint64_t key; /**< Ascending pass-local ordering key. */
	uint32_t pipeline; /**< Pipeline table index. */
	const vrx_t2_vertex_t *vertices; /**< Vertex bindings. */
	size_t vertex_count; /**< Number of vertex bindings. */
	const vrx_t2_storage_t *storage; /**< Storage bindings. */
	size_t storage_count; /**< Number of storage bindings. */
	const vrx_t2_sampler_t *samplers; /**< Sampler bindings. */
	size_t sampler_count; /**< Number of sampler bindings. */
	const vrx_t2_uniform_t *uniforms; /**< Uniform blocks. */
	size_t uniform_count; /**< Number of uniform blocks. */
	bool indexed; /**< Use indexed drawing. */
	vrx_buffer_handle_t index_buffer; /**< Index buffer when indexed. */
	uint32_t index_offset; /**< Index-buffer byte offset. */
	uint32_t index_size; /**< Index width, 2 or 4 bytes. */
	uint32_t count; /**< Vertex or index count. */
	uint32_t instances; /**< Instance count. */
	uint32_t first; /**< First vertex or index. */
	int32_t vertex_offset; /**< Indexed draw vertex offset. */
	uint32_t first_instance; /**< First instance. */
} vrx_t2_draw_t;

/** @brief Private packet storage. */
typedef struct vrx_t2_packet vrx_t2_packet_t;
/** @brief Private sorting scratch entry. */
typedef struct vrx_t2_sort_entry vrx_t2_sort_entry_t;

/** @brief Single-owner producer storage. */
typedef struct {
	vrx_commands_t commands; /**< Owned packet command data. */
	vrx_t2_packet_t *packets; /**< Owned packet records. */
	size_t count; /**< Recorded packet count. */
	size_t capacity; /**< Packet capacity. */
} vrx_t2_producer_t;

/** @brief Reusable pass-collection scratch storage. */
typedef struct {
	vrx_t2_sort_entry_t *entries; /**< Owned sorting scratch. */
	size_t capacity; /**< Maximum packets in a pass. */
} vrx_t2_collector_t;

/** @brief Allocate one producer's fixed-capacity packet and command storage.
 *  @param[out] producer Destination producer.
 *  @param[in] max_packets Packet capacity.
 *  @param[in] max_commands Command capacity.
 *  @param[in] max_uniform_bytes Uniform byte capacity.
 *  @return true on success, false for invalid sizes or allocation failure.
 */
bool vrx_t2_producer_init(vrx_t2_producer_t *producer, size_t max_packets,
    size_t max_commands, size_t max_uniform_bytes);
/** @brief Reset a producer for the active frame.
 *  @param[in,out] producer Initialized producer.
 *  @param[in] ring Active frame ring.
 *  @return true on success, false for invalid state.
 */
bool vrx_t2_producer_reset(vrx_t2_producer_t *producer, const vrx_gring_allocator_t *ring);
/** @brief Copy one draw. On failure the producer is unchanged.
 *  @param[in,out] producer Active producer.
 *  @param[in] draw Self-contained draw descriptor.
 *  @return true on success, false for invalid data or exhausted capacity.
 */
bool vrx_t2_producer_draw(vrx_t2_producer_t *producer, const vrx_t2_draw_t *draw);
/** @brief Release producer storage.
 *  @param[in,out] producer Initialized producer.
 */
void vrx_t2_producer_fini(vrx_t2_producer_t *producer);

/** @brief Allocate sorting scratch for at most @p max_packets per pass.
 *  @param[out] collector Destination collector.
 *  @param[in] max_packets Scratch capacity.
 *  @return true on success, false for invalid size or allocation failure.
 */
bool vrx_t2_collector_init(vrx_t2_collector_t *collector, size_t max_packets);
/** @brief Release sorting scratch.
 *  @param[in,out] collector Initialized collector.
 */
void vrx_t2_collector_fini(vrx_t2_collector_t *collector);

/** @brief Append sorted draws for one pass, without opening or closing it.
 *
 *  Join producers first. @p passes is the complete list of unique caller pass
 *  IDs for this frame; each packet must name one of them. Invoke this function
 *  inside each render pass in the desired pass order. Equal keys follow the
 *  supplied producer order, then local packet order. The requirements table
 *  must be the same table used by the backend with the same pipeline indices.
 *  Destination is unchanged on failure.
 *  @param[in,out] collector Initialized scratch storage.
 *  @param[in,out] destination Active frame command list.
 *  @param[in] pass Pass ID to emit.
 *  @param[in] passes Complete array of valid pass IDs.
 *  @param[in] pass_count Number of valid pass IDs.
 *  @param[in] producers Producer pointers in deterministic tie order.
 *  @param[in] producer_count Number of producers.
 *  @param[in] requirements Shared pipeline requirements table.
 *  @param[in] pipeline_count Number of requirements entries.
 *  @return true on success, false for invalid input or exhausted capacity.
 */
bool vrx_t2_emit_pass(vrx_t2_collector_t *collector, vrx_commands_t *destination,
    uint32_t pass, const uint32_t *passes, size_t pass_count,
    vrx_t2_producer_t *const *producers, size_t producer_count,
    const vrx_pipeline_requirements_t *requirements, size_t pipeline_count);
