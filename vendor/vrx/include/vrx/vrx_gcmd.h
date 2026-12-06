#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdalign.h>
#include "vrx/vrx_stream.h"

typedef enum {
	VRX_GCMD_TAG_MESH      = 0,
	VRX_GCMD_TAG_PARTICLES = 1,
} vrx_gcmd_tag_t;

typedef struct {
	float    model_matrix[16];
	uint16_t mesh_buffer_id;
	uint32_t index_count;
	uint32_t first_index;
	int32_t  vertex_offset;
} vrx_gcmd_mesh_t;

typedef struct {
	float    emitter_pos[4];
	uint16_t mesh_buffer_id;
	uint32_t particle_count;
} vrx_gcmd_particles_t;

static inline void vrx_stream_submit_mesh(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_mesh_t *cmd)
{
	vrx_stream_push(s, tid, key, VRX_GCMD_TAG_MESH, cmd, sizeof(*cmd), alignof(vrx_gcmd_mesh_t));
}

static inline void vrx_stream_submit_particles(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_particles_t *cmd)
{
	vrx_stream_push(s, tid, key, VRX_GCMD_TAG_PARTICLES, cmd, sizeof(*cmd), alignof(vrx_gcmd_particles_t));
}
