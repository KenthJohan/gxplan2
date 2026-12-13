#pragma once

/** @file
 *  @brief Tier-2 command encoding and sorted-stream compilation.
 *
 *  Command lists are a compact backend-neutral replay format. Their binary
 *  layout is consumed by VRX backends and is not intended as a serialization or
 *  file interchange format.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "vrx/vrx_transforms.h"
#include "vrx/vrx_stream.h"

/** @brief Tier-2 command opcodes. */
typedef enum {
	VRX_T2OP_BEGIN_COPY_PASS,
	VRX_T2OP_UPLOAD_BUFFER,
	VRX_T2OP_END_COPY_PASS,
	VRX_T2OP_BEGIN_RENDER_PASS,
	VRX_T2OP_END_RENDER_PASS,
	VRX_T2OP_BIND_PIPELINE,
	VRX_T2OP_BIND_MATERIAL,
	VRX_T2OP_BIND_VERTEX_BUFFER,
	VRX_T2OP_BIND_INDEX_BUFFER,
	VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER,
	VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER,
	VRX_T2OP_PUSH_MODEL_MATRIX,
	VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET,
	VRX_T2OP_DRAW_INDEXED,
	VRX_T2OP_DRAW_ARRAY,
} vrx_t2op_t;

/** @brief Command header without operands. */
typedef struct {
	uint32_t op; /**< @ref vrx_t2op_t value. */
} vrx_t2cmd_op_t;

/** @brief Upload from the active frame's transfer buffer to a dynamic buffer. */
typedef struct {
	uint32_t           op;                /**< @c VRX_T2OP_UPLOAD_BUFFER. */
	uint32_t           source_offset;     /**< Offset in the mapped staging buffer. */
	uint64_t           source_generation; /**< Unique identity of this staging mapping. */
	vrx_buffer_slice_t destination;       /**< GPU range including four-byte transfer padding. */
} vrx_t2cmd_upload_buffer_t;

/** @brief Pipeline or material handle binding command. */
typedef struct {
	uint32_t op;     /**< @ref vrx_t2op_t value. */
	uint32_t handle; /**< Pipeline or material handle. */
} vrx_t2cmd_bind_handle_t;

/** @brief Buffer binding command. */
typedef struct {
	uint32_t           op;           /**< @ref vrx_t2op_t value. */
	uint32_t           element_size; /**< Vertex stride or index element size in bytes. */
	vrx_buffer_slice_t slice;        /**< Full range and identity for replay validation. */
} vrx_t2cmd_bind_buffer_t;

/** @brief Inline model-matrix push command for array draws. */
typedef struct {
	uint32_t op;         /**< @c VRX_T2OP_PUSH_MODEL_MATRIX. */
	float    matrix[16]; /**< Column-major model matrix. */
} vrx_t2cmd_model_matrix_t;

/** @brief Base index in the 16-byte-stride instance-index table. */
typedef struct {
	uint32_t op;    /**< @c VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET. */
	uint32_t index; /**< Index of the first 16-byte instance record. */
} vrx_t2cmd_instance_index_offset_t;

/** @brief Shader-visible transform index with a 16-byte stride. */
typedef struct {
	uint32_t index;      /**< Absolute transform table index. */
	uint32_t padding[3]; /**< Padding reserved to establish the shader stride. */
} vrx_t2_instance_index_t;

/** @brief Storage-buffer binding command. */
typedef struct {
	uint32_t            op;     /**< @ref vrx_t2op_t value. */
	uint32_t            slot;   /**< Vertex storage binding slot. */
	vrx_buffer_handle_t buffer; /**< Frame storage identity. */
} vrx_t2cmd_bind_storage_t;

/** @brief Indexed or array draw command. */
typedef struct {
	uint32_t op;             /**< @ref vrx_t2op_t draw opcode. */
	uint32_t count;          /**< Index or vertex count. */
	uint32_t instance_count; /**< Instance count. */
} vrx_t2cmd_draw_t;

/** @brief Return encoded size, or zero for an unknown opcode.
 *  @param[in] op Encoded opcode.
 *  @return Command size in bytes.
 */
size_t vrx_t2_op_size(uint32_t op);

/** @brief Compilation policy, independent of the caller's ordering contract. */
typedef enum {
	VRX_COMPILE_OPTIMIZED, /**< Combine compatible adjacent draws and uploads. */
	VRX_COMPILE_REFERENCE, /**< Emit individual draws and separate uploads. */
} vrx_compile_mode_t;

/** @brief Statistics for one successful compile, including its sorted input. */
typedef struct {
	uint32_t input_draws;       /**< T1 draws. */
	uint32_t emitted_draws;     /**< T2 draws. */
	uint32_t batches;           /**< Runs combining two or more draws. */
	uint64_t instances;         /**< Total instances including array draws. */
	uint32_t pipeline_changes;  /**< Pipeline binds. */
	uint32_t material_changes;  /**< Material binds. */
	uint64_t buffer_changes;    /**< Vertex, index and storage binds. */
	uint32_t requested_copies;  /**< Successful staging allocations. */
	uint32_t emitted_copies;    /**< Physical uploads. */
	uint64_t useful_bytes;      /**< Requested staging bytes. */
	uint64_t transferred_bytes; /**< Physical upload bytes. */
	uint64_t peak_bytes;        /**< Frame working set as defined in the README. */
	uint64_t sort_ns;           /**< Input gathering and sorting. */
	uint64_t batch_ns;          /**< Batch formation within compilation. */
	uint64_t compile_ns;        /**< Full compilation excluding sorting. */
} vrx_compile_stats_t;

/** @brief Internal reusable batch storage. */
typedef struct vrx_t2_batch vrx_t2_batch_t;

/** @brief Reusable byte buffer containing a compiled command sequence.
 *
 *  The list owns `buffer`. Treat the encoded bytes as opaque unless
 *  implementing a VRX backend in lockstep with @ref vrx_t2op_t.
 */
typedef struct {
	uint8_t                     *buffer;         /**< Owned encoded command storage. */
	size_t                       head;           /**< Number of valid bytes. */
	size_t                       capacity;       /**< Allocation capacity in bytes. */
	const vrx_gring_allocator_t *ring;           /**< Frame whose staging data is referenced. */
	uint64_t                     generation;     /**< Frame identity captured during compilation. */
	uint32_t                     staging_size;   /**< Staging high water including padding and gaps. */
	uint64_t                     plan_revision;  /**< Frozen upload plan within this frame. */
	vrx_compile_stats_t          stats;          /**< Cleared on reset or failure. */
	vrx_t2_batch_t              *batches;        /**< Owned batch workspace. */
	size_t                       batch_capacity; /**< Number of allocated batch records. */
} vrx_t2cmd_list_t;

/** @brief Initialize an empty command list.
 *  @param[out] list List object to initialize.
 *  @note Setup-only constant-time operation; no heap allocation occurs.
 */
void vrx_t2cmd_list_init(vrx_t2cmd_list_t *list);

/** @brief Release command-list storage and zero the object.
 *  @param[in,out] list List to release.
 *  @note Not a hot path. Do not race with compile or replay.
 */
void vrx_t2cmd_list_free(vrx_t2cmd_list_t *list);

/** @brief Discard encoded commands while retaining peak capacity.
 *  @param[in,out] list List to clear.
 *  @note Frame-boundary hot path. Constant-time and allocation-free; prefer it
 *  through @ref vrx_t2cmd_compile instead of freeing and reinitializing per frame.
 */
void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list);

/** @brief Compile and validate a freshly sorted stream into a reusable list.
 *
 *  Compilation replaces the list contents, emits state changes and draws in
 *  sort order, coalesces only explicitly compatible batchable indexed draws, and
 *  appends generated instance-index tables to the active frame ring. Uploads
 *  covering exactly the frozen requests precede the render operations. On
 *  failure compiler reservations roll back and the list is cleared. The
 *  stream must stay sorted until compilation completes.
 *  For frame submission, no allocations or staging writes may occur after
 *  compilation. Recompilation replaces the frozen plan and invalidates old
 *  lists. Keep the ring and generation valid until submit. Discard lists
 *  before reinitializing the ring.
 *
 *  @param[in,out] list Initialized reusable destination list.
 *  @param[in] stream Stream whose sorted snapshot represents the frame.
 *  @param[in,out] ring Active staging ring for the stream recording generation.
 *  @param[in,out] transforms Active transform registry for @p ring, required
 *  for indexed commands.
 *  @param[in] mode Optimized emission or individual reference draws.
 *  @return true on success, false for invalid commands, references, or storage
 *  capacity, or for command-list allocation failure.
 *  @warning Frame-boundary hot path. Complexity is proportional to commands,
 *  instances, and validation work. The list may reallocate on a new peak size,
 *  so reuse and warm it; do not call from individual producer threads.
 */
bool vrx_t2cmd_compile(vrx_t2cmd_list_t *list, const vrx_stream_t *stream, vrx_gring_allocator_t *ring, vrx_transforms_t *transforms, vrx_compile_mode_t mode);
