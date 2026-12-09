#pragma once

/** @file
 *  @brief Typed draw commands and producer-side stream submission.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdalign.h>
#include "vrx/vrx_stream.h"

/** @brief Payload tags used by sorted stream entries. */
typedef enum {
	VRX_GCMD_TAG_INDEXED = 0, /**< @ref vrx_gcmd_indexed_t payload. */
	VRX_GCMD_TAG_ARRAY,       /**< @ref vrx_gcmd_array_t payload. */
} vrx_gcmd_tag_t;

/** @brief Indexed-draw behavioral flags. */
typedef enum {
	/** Permit adjacent compatible indexed commands to become one instanced draw.
	 *  The caller asserts that combining these draws preserves required order and
	 *  that all referenced transforms are contiguous per command.
	 */
	VRX_GCMD_INDEXED_BATCHABLE = 1u << 0,
} vrx_gcmd_indexed_flags_t;

/** @brief Indexed draw payload recorded in a command stream. */
typedef struct {
	uint16_t vbo_handle;       /**< Registered vertex buffer handle. */
	uint16_t ibo_handle;       /**< Registered index buffer handle. */
	/** Vertex buffer byte offset, or a dynamic staging slice byte offset. */
	uint32_t vertex_byte_offset;
	/** Index buffer byte offset, aligned to the registered index element size. */
	uint32_t index_byte_offset;
	uint32_t count;            /**< Number of indices; must be nonzero. */
	uint32_t instance_count;   /**< Number of instances; must be nonzero. */
	/** First matrix slot. The next @ref instance_count slots must be allocated. */
	uint32_t transform_index;
	/** Combination of @ref vrx_gcmd_indexed_flags_t values. */
	uint32_t flags;
} vrx_gcmd_indexed_t;

/** @brief Non-indexed draw payload carrying one inline model matrix. */
typedef struct {
	float    model_matrix[16]; /**< Column-major model matrix expected by the shader. */
	uint16_t vbo_handle;       /**< Registered vertex buffer handle. */
	uint32_t vertex_byte_offset; /**< Byte offset in the selected buffer. */
	uint32_t count;            /**< Number of vertices; must be nonzero. */
	uint32_t instance_count;   /**< Number of instances; must be nonzero. */
} vrx_gcmd_array_t;

/** @brief Copy an indexed draw into one thread-owned stream bucket.
 *
 *  The command object is copied, so the caller may immediately reuse it. On
 *  success it remains valid in the stream until the bucket is cleared. A thread
 *  id must have exactly one producer; different thread ids may submit in
 *  parallel.
 *
 *  @param[in,out] s Initialized stream.
 *  @param[in] tid Exclusive bucket id for this producer.
 *  @param[in] key Sort key, normally constructed with @ref VRX_KEY_MAKE.
 *  @param[in] cmd Command to copy; must not be NULL.
 *  @return true on success, false for invalid state, invalid ids, or exhausted
 *  entry or payload capacity.
 *  @warning Producer hot path. Keep this path allocation-free and avoid adding
 *  sorting, validation, GPU work, or shared synchronization here.
 */
bool vrx_stream_submit_indexed(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_indexed_t *cmd);

/** @brief Copy a non-indexed draw into one thread-owned stream bucket.
 *
 *  Ownership, threading, capacity, and key rules are the same as
 *  @ref vrx_stream_submit_indexed.
 *
 *  @param[in,out] s Initialized stream.
 *  @param[in] tid Exclusive bucket id for this producer.
 *  @param[in] key Sort key, normally constructed with @ref VRX_KEY_MAKE.
 *  @param[in] cmd Command to copy; must not be NULL.
 *  @return true on success, false for invalid state or exhausted capacity.
 *  @warning Producer hot path. The payload is copied by value; do not retain or
 *  perform additional per-draw setup here.
 */
bool vrx_stream_submit_array(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_array_t *cmd);
