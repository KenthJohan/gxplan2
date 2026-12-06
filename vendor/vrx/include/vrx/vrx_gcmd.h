#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdalign.h>
#include "vrx/vrx_stream.h"

#define VRX_INVALID_HANDLE UINT16_MAX

typedef enum {
	VRX_GCMD_TAG_INDEXED = 0,
} vrx_gcmd_tag_t;

typedef struct {
	float    model_matrix[16];   // World transform (identity matrix for screen-space UI/particles)
	uint16_t vbo_handle;         // Static mesh handle
	uint16_t ibo_handle;         // Static index handle. VRX_INVALID_HANDLE if not used.
	uint32_t vertex_byte_offset; // 0 for standalone static mesh, or slice.byte_offset for dynamic
	uint32_t index_byte_offset;  // 0 for standalone static mesh, or slice.byte_offset for dynamic
	uint32_t count;              // Number of indices to draw when using an index buffer, or number of vertices to draw if ibo_handle is VRX_INVALID_HANDLE
	uint32_t instance_count;     // 1 for standard draw, N for instanced meshes/particles
	uint8_t  index_size;         // 2 or 4 bytes for indexed draws; 0 otherwise
} vrx_gcmd_indexed_t;

bool vrx_stream_submit_indexed(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_indexed_t *cmd);
