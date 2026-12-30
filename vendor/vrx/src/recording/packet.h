#pragma once

#include "vrx/vrx_record.h"
#include "../resources/bindings.h"
#include "../logical.h"

/* In an encoder arena each header is immediately followed by exactly one
 * typed payload. Both sizes preserve payload alignment for the next pair. */
typedef enum { VRX_INDEXED,
	VRX_ARRAY } vrx_packet_type_t;
typedef struct {
	uint32_t sequence, depth;
	uint16_t group, pipeline, material; /* Declaration index, independent of physical order. */
	uint8_t  tag, flags;
} vrx_packet_t;

/* Explicit recording authenticates frame storage. Graph joins can also
 * select a pinned typed table by its owner ID. */
typedef struct {
	vrx_geometry_t geometry;
	uint32_t       instance_offset, instance_bytes, instance_count;
	/* One owner consumes at least one transfer word. Check both fields
	 * before packing so invalid producer data never aliases a valid ID. */
	uint32_t instance_owner : 30;
	uint32_t flags : 2;
} vrx_indexed_packet_t;
_Static_assert(sizeof(vrx_indexed_packet_t) == 64, "indexed T1 payload budget");
_Static_assert(sizeof(vrx_packet_t) == 16, "T1 header budget");
_Static_assert(sizeof(vrx_packet_t) % _Alignof(vrx_indexed_packet_t) == 0 &&
               sizeof(vrx_packet_t) % _Alignof(vrx_gcmd_array_t) == 0 &&
               sizeof(vrx_indexed_packet_t) % _Alignof(vrx_gcmd_array_t) == 0 &&
               sizeof(vrx_gcmd_array_t) % _Alignof(vrx_indexed_packet_t) == 0,
"packet alignment");

static inline const void *vrx_payload(const vrx_packet_t *packet)
{
	return packet + 1;
}

static inline const vrx_geometry_t *vrx_packet_geometry(const vrx_packet_t *packet)
{
	if (packet->tag == VRX_ARRAY)
		return &((const vrx_gcmd_array_t *)vrx_payload(packet))->geometry;
	return &((const vrx_indexed_packet_t *)vrx_payload(packet))->geometry;
}

/* An indirect draw appends a producer selection after its indexed payload.
 * The header flag is private and has no ordering semantics. */
enum { VRX_PACKET_INDIRECT = 1u << 7,
	VRX_PACKET_GENERATED   = 1u << 6,
	VRX_PACKET_MODE_SHIFT  = 4 };

static inline vrx_indirect_mode_t vrx_packet_mode(const vrx_packet_t *p)
{
	return (p->flags >> VRX_PACKET_MODE_SHIFT) & 3u;
}
typedef struct {
	vrx_version_id_t   version;
	vrx_buffer_slice_t arguments;
	union {
		struct {
			uint32_t offset, source;
		}; /* Frame-local CPU upload. */
		vrx_buffer_slice_t records; /* Whole generated prefix in a plan. */
	};
} vrx_argument_input_t;
_Static_assert(sizeof(vrx_indexed_arguments_t) == 20, "indexed ABI");
static inline const vrx_argument_input_t *vrx_argument_input(const vrx_packet_t *p)
{
	return (const void *)((const vrx_indexed_packet_t *)vrx_payload(p) + 1);
}

typedef struct vrx_worker {
	struct vrx_recording *owner;
	uint8_t              *arena;
	struct vrx_graph_log *log;
	size_t                bytes;
	uint32_t              count;
} __attribute__((aligned(64))) vrx_worker_t;

/* No padding between packets. A direct indexed packet is the unique
 * minimum, so equality proves the stride of every packet in the arena. */
_Static_assert(sizeof(vrx_gcmd_array_t) > sizeof(vrx_indexed_packet_t), "minimum T1 payload");
static inline bool vrx_worker_direct_indexed(const vrx_worker_t *w)
{
	return w->bytes == w->count * (sizeof(vrx_packet_t) + sizeof(vrx_indexed_packet_t));
}

typedef struct vrx_recording {
	vrx_bindings_t        *bindings;
	vrx_resources_t       *resources;
	vrx_gring_allocator_t *ring;
	uint64_t               generation;
	vrx_encoder_desc_t     limits;
	vrx_worker_t          *workers;
	bool                   graph;
	vrx_renderer_t        *renderer;
	vrx_texture_view_t     target;
	vrx_plan_frame_t       plan;
	struct vrx_joined     *joined;
	size_t                 graph_capacity;
	uint16_t               lookup[256];
	const vrx_pass_t      *passes; /* Copied into the active submission plan. */
	vrx_phase_desc_t      *phases;
	uint32_t               pass_count, group_count, phase_capacity;
} vrx_recording_t;
