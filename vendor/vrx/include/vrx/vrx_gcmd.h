#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdalign.h>
#include "vrx/vrx_stream.h"

typedef enum {
	VRX_GCMD_TAG_INDEXED = 0,
	VRX_GCMD_TAG_ARRAY,
} vrx_gcmd_tag_t;

typedef enum {
	VRX_GCMD_INDEXED_BATCHABLE = 1u << 0,
} vrx_gcmd_indexed_flags_t;

typedef struct {
	uint16_t vbo_handle;
	uint16_t ibo_handle;
	uint32_t vertex_byte_offset; // 0 for standalone static mesh, or slice.byte_offset for dynamic
	uint32_t index_byte_offset;  // 0 for standalone static mesh, or slice.byte_offset for dynamic
	uint32_t count;              // Number of indices
	uint32_t instance_count;     // 1 for standard draw, N for instanced meshes/particles
	uint32_t transform_index;    // Base matrix index; every contiguous source matrix must be allocated
	uint32_t flags;              // VRX_GCMD_INDEXED_*; batching is opt-in for order-independent draws
} vrx_gcmd_indexed_t;

typedef struct {
	float    model_matrix[16];
	uint16_t vbo_handle;
	uint32_t vertex_byte_offset;
	uint32_t count; // Number of vertices
	uint32_t instance_count;
} vrx_gcmd_array_t;

bool vrx_stream_submit_indexed(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_indexed_t *cmd);
bool vrx_stream_submit_array(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_array_t *cmd);
