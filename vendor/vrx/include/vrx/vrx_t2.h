#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "vrx/vrx_transforms.h"
#include "vrx/vrx_stream.h"

// Reserved buffer handles shared by the compiler and rendering backend.
enum {
	VRX_DYNAMIC_VERTEX_BUFFER = 0,
	VRX_DYNAMIC_INDEX_BUFFER = 1,
	VRX_DYNAMIC_STORAGE_BUFFER = 2,
	VRX_DYNAMIC_BUFFER_COUNT = 3
};

typedef enum {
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
} vrx_t2cmd_instance_index_offset_t;

typedef struct {
	uint32_t index;
	uint32_t padding[3];
} vrx_t2_instance_index_t;

typedef struct {
	uint32_t op;
	uint32_t handle;
	uint32_t slot;
} vrx_t2cmd_bind_storage_t;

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

/* Compile a sorted stream, validating transforms and allocating instance indices in the active frame. */
bool vrx_t2cmd_compile(vrx_t2cmd_list_t *list, const vrx_stream_t *stream, vrx_transforms_t *transforms);
