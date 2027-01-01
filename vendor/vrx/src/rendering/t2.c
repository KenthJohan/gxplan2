#include "vrx_t2.h"
#include <string.h>

size_t vrx_t2_op_size(uint32_t op)
{
	switch (op) {
	case VRX_T2OP_BEGIN_COPY_PASS:
	case VRX_T2OP_END_COPY_PASS:
	case VRX_T2OP_END_RENDER_PASS:
		return sizeof(vrx_t2cmd_op_t);
	case VRX_T2OP_DISPATCH:
		return sizeof(vrx_t2cmd_dispatch_t);
	case VRX_T2OP_BEGIN_GRAPH_PASS:
		return sizeof(vrx_t2cmd_graph_pass_t);
	case VRX_T2OP_NEXT_GRAPH_GROUP:
		return sizeof(vrx_t2cmd_graph_group_t);
	case VRX_T2OP_BEGIN_RENDER_PASS:
		return sizeof(vrx_t2cmd_render_pass_t);
	case VRX_T2OP_COPY_BUFFER:
		return sizeof(vrx_t2cmd_copy_buffer_t);
	case VRX_T2OP_UPLOAD_BUFFER:
		return sizeof(vrx_t2cmd_upload_buffer_t);
	case VRX_T2OP_BIND_SAMPLERS:
		return sizeof(vrx_t2cmd_samplers_t);
	case VRX_T2OP_BIND_PIPELINE:
	case VRX_T2OP_BIND_MATERIAL:
		return sizeof(vrx_t2cmd_bind_handle_t);
	case VRX_T2OP_BIND_VERTEX_BUFFER:
	case VRX_T2OP_BIND_INDEX_BUFFER:
		return sizeof(vrx_t2cmd_bind_buffer_t);
	case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
	case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER:
		return sizeof(vrx_t2cmd_bind_storage_t);
	case VRX_T2OP_PUSH_MODEL_MATRIX:
		return sizeof(vrx_t2cmd_model_matrix_t);
	case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET:
	case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET:
		return sizeof(vrx_t2cmd_instance_index_offset_t);
	case VRX_T2OP_DRAW_INDEXED_RUN:
		return sizeof(vrx_t2cmd_run_t);
	case VRX_T2OP_DRAW_INDEXED_INDIRECT:
		return sizeof(vrx_t2cmd_indirect_t);
	case VRX_T2OP_DRAW_INDEXED:
	case VRX_T2OP_DRAW_ARRAY:
		return sizeof(vrx_t2cmd_draw_t);
	default:
		return 0;
	}
}

size_t vrx_skip_pass(const vrx_t2cmd_list_t *list, size_t cursor)
{
	uint32_t op;
	do {
		memcpy(&op, list->buffer + cursor, sizeof(op));
		cursor += vrx_t2_op_size(op);
	} while (op != VRX_T2OP_END_RENDER_PASS);
	return cursor;
}
