#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "vrx/vrx_stream.h"

typedef enum {
	VRX_T2OP_BEGIN_RENDER_PASS,
	VRX_T2OP_END_RENDER_PASS,
	VRX_T2OP_BIND_PIPELINE,
	VRX_T2OP_BIND_MATERIAL,
	VRX_T2OP_BIND_VERTEX_BUFFER,
	VRX_T2OP_BIND_INDEX_BUFFER,
	VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER,
	VRX_T2OP_PUSH_MODEL_MATRIX,
	VRX_T2OP_PUSH_TRANSFORM_INDEX,
	VRX_T2OP_DRAW_INDEXED,
	VRX_T2OP_DRAW_ARRAY,
} vrx_t2op_t;

typedef struct {
	uint32_t op;
} vrx_t2cmd_op_t;

typedef struct {
	uint32_t op;
	uint32_t handle;
} vrx_t2cmd_bind_handle_t;

typedef struct {
	uint32_t op;
	uint32_t handle;
	uint32_t byte_offset;
} vrx_t2cmd_bind_buffer_t;

typedef struct {
	uint32_t op;
	float    matrix[16];
} vrx_t2cmd_model_matrix_t;

typedef struct {
	uint32_t op;
	uint32_t index;
} vrx_t2cmd_transform_index_t;

typedef struct {
	uint32_t op;
	uint32_t count;
	uint32_t instance_count;
} vrx_t2cmd_draw_t;

typedef struct {
	uint8_t *buffer;
	size_t   head;
	size_t   capacity;
} vrx_t2cmd_list_t;

void vrx_t2cmd_list_init(vrx_t2cmd_list_t *list);
void vrx_t2cmd_list_free(vrx_t2cmd_list_t *list);
void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list);

/* Compile a current sorted stream, replacing list contents. On failure, the list is empty. */
bool vrx_t2cmd_compile(vrx_t2cmd_list_t *list, const vrx_stream_t *stream);
