#pragma once

#include "vrx/vrx_cmd.h"

typedef enum {
	VRX_CMD_UPLOAD,
	VRX_CMD_BEGIN_RENDER,
	VRX_CMD_END_RENDER,
	VRX_CMD_BIND_PIPELINE,
	VRX_CMD_BIND_VERTEX,
	VRX_CMD_BIND_INDEX,
	VRX_CMD_BIND_STORAGE,
	VRX_CMD_BIND_SAMPLER,
	VRX_CMD_UNIFORM,
	VRX_CMD_DRAW,
	VRX_CMD_DRAW_INDEXED
} vrx_cmd_op_t;

struct vrx_recorded_command {
	vrx_cmd_op_t op;
	union {
		struct { vrx_buffer_handle_t buffer; uint32_t destination, source, size; } upload;
		vrx_render_pass_desc_t pass;
		uint32_t pipeline;
		struct { vrx_buffer_handle_t buffer; uint32_t slot, offset; } vertex;
		struct { vrx_buffer_handle_t buffer; uint32_t offset, size; } index;
		struct { vrx_buffer_handle_t buffer; vrx_shader_stage_t stage; uint32_t slot; } storage;
		struct { vrx_texture_handle_t texture; vrx_shader_stage_t stage; uint32_t slot, sampler; } sampler;
		struct { size_t offset; uint32_t size, slot; vrx_shader_stage_t stage; } uniform;
		struct { uint32_t count, instances, first, first_instance; int32_t vertex_offset; } draw;
	} value;
};

bool vrx_commands_append_range(vrx_commands_t *list, const vrx_commands_t *source,
    size_t start, size_t count, size_t data_start, size_t data_size);
