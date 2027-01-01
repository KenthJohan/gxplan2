#pragma once
#include "vrx/vrx_t2.h"
#include "vrx/vrx_compute.h"

/** @brief Tier-2 command opcodes. */
typedef enum {
	VRX_T2OP_BEGIN_COPY_PASS,
	VRX_T2OP_UPLOAD_BUFFER,
	VRX_T2OP_COPY_BUFFER,
	VRX_T2OP_END_COPY_PASS,
	VRX_T2OP_DISPATCH,
	VRX_T2OP_BEGIN_GRAPH_PASS,
	VRX_T2OP_BEGIN_RENDER_PASS,
	VRX_T2OP_END_RENDER_PASS,
	VRX_T2OP_BIND_PIPELINE,
	VRX_T2OP_BIND_MATERIAL,
	VRX_T2OP_BIND_SAMPLERS,
	VRX_T2OP_BIND_VERTEX_BUFFER,
	VRX_T2OP_BIND_INDEX_BUFFER,
	VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER,
	VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER,
	VRX_T2OP_PUSH_MODEL_MATRIX,
	VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET,
	VRX_T2OP_PUSH_LOGICAL_ID_OFFSET,
	VRX_T2OP_DRAW_INDEXED_INDIRECT,
	VRX_T2OP_DRAW_INDEXED,
	VRX_T2OP_DRAW_ARRAY,
	VRX_T2OP_NEXT_GRAPH_GROUP,
	VRX_T2OP_DRAW_INDEXED_RUN,
} vrx_t2op_t;

typedef struct {
	uint32_t            op, offset;
	vrx_buffer_handle_t buffer;
} vrx_t2cmd_indirect_t;

typedef struct {
	vrx_t2cmd_indirect_t fetch;
	uint32_t             mode, capacity, stride, count_offset;
} vrx_t2cmd_run_t;

/** @brief Command header without operands. */
typedef struct {
	uint32_t op; /**< @ref vrx_t2op_t value. */
} vrx_t2cmd_op_t;

/** @brief Begin one physical render pass with explicit attachment operations. */
typedef struct {
	uint32_t               op;     /**< VRX_T2OP_BEGIN_RENDER_PASS. */
	uint32_t               target; /**< Explicit window slot or graph transient index, according to opcode. */
	vrx_color_attachment_t color;  /**< Operations on the selected frame target. */
} vrx_t2cmd_render_pass_t;

/* Two live groups can have identical attachment actions and draw counts. */
typedef struct {
	vrx_t2cmd_render_pass_t pass;
	uint32_t                work;
} vrx_t2cmd_graph_pass_t;

/* A logical boundary inside a physical pass. Bindings remain live. */
typedef struct {
	uint32_t op, work;
} vrx_t2cmd_graph_group_t;

/** @brief Publish an exact range from this frame's logical upload space. */
typedef struct {
	uint32_t           op;                /**< @c VRX_T2OP_UPLOAD_BUFFER. */
	uint32_t           source_offset;     /**< Logical source offset, resolved by the slot owner. */
	uint64_t           source_generation; /**< Generation of these slot mappings. */
	vrx_buffer_slice_t destination;       /**< GPU range including four-byte transfer padding. */
} vrx_t2cmd_upload_buffer_t;

/* Scheduled device transfer. The source length equals the destination length. */
typedef struct {
	uint32_t            op, source_offset;
	vrx_buffer_handle_t source;
	vrx_buffer_slice_t  destination;
} vrx_t2cmd_copy_buffer_t;

/* No pointers or implicit binding state. The registered pipeline determines
 * the split between read-only and writable storage. */
typedef struct {
	uint32_t             op, groups[3];
	vrx_compute_handle_t pipeline;
	vrx_buffer_slice_t   buffers[VRX_COMPUTE_BINDINGS];
} vrx_t2cmd_dispatch_t;

/** @brief Pipeline or material handle binding command. */
typedef struct {
	uint32_t op;     /**< @ref vrx_t2op_t value. */
	uint32_t handle; /**< Pipeline or material handle. */
} vrx_t2cmd_bind_handle_t;

/* Changed texture/sampler pairs from the currently selected material. */
typedef struct {
	uint32_t op, material, first, count;
} vrx_t2cmd_samplers_t;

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

/** @brief Shader-visible instance reference with a 16-byte stride. */
typedef struct {
	uint32_t byte_offset;                  /**< Absolute byte offset in frame storage. */
	uint32_t sequence, local_id, reserved; /* Last three words zero in the index-only layout. */
} vrx_instance_record_t;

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
/* Advance past an unavailable window's validated pass, starting after BEGIN. */
size_t vrx_skip_pass(const vrx_t2cmd_list_t *list, size_t cursor);
_Static_assert(sizeof(vrx_instance_record_t) == 16, "shader record stride");
