#pragma once
#include "../vrx_t2.h"

/* Private replay trial. T2 selects a validated slice, while the draw
 * determines which part of its address belongs in the native binding. */
typedef struct {
	vrx_t2cmd_bind_buffer_t selected;
	vrx_buffer_handle_t     buffer;
	uint32_t                offset, width;
} vrx_index_state_t;

static inline bool vrx_index_change(vrx_index_state_t *s, vrx_t2op_t op, uint32_t *first)
{
	switch (op) {
	case VRX_T2OP_BEGIN_GRAPH_PASS:
	case VRX_T2OP_BEGIN_RENDER_PASS:
		*s = (vrx_index_state_t){0};
		return false;
	case VRX_T2OP_DRAW_INDEXED:
		*first = s->selected.slice.byte_offset / s->selected.element_size;
		break;
	case VRX_T2OP_DRAW_INDEXED_INDIRECT:
	case VRX_T2OP_DRAW_INDEXED_RUN:
		break;
	default:
		return false;
	}
	uint32_t offset = op == VRX_T2OP_DRAW_INDEXED ? 0 : s->selected.slice.byte_offset;
	if (s->buffer.id == s->selected.slice.buffer.id && s->width == s->selected.element_size && s->offset == offset)
		return false;
	s->buffer = s->selected.slice.buffer;
	s->width  = s->selected.element_size;
	s->offset = offset;
	return true;
}
