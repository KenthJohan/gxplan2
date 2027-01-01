#pragma once
#include "packet.h"

/* Graph-only selection column, in worker packet order. The join fills
 * physical operands from the named arrays and links each group's inputs. */
typedef struct vrx_draw_input {
	vrx_work_id_t           work;
	uint32_t                sample_count;
	vrx_mesh_t              mesh;
	vrx_version_id_t        instances;
	vrx_elements_t          vertices, indices, records;
	const vrx_version_id_t *samples;
	vrx_packet_t           *packet;
	uint32_t                vertex_stride;
	uint32_t                generation;
	vrx_buffer_handle_t     instance_buffer;
	struct vrx_draw_input  *next;
	vrx_material_views_t    material;
} vrx_draw_input_t;

typedef struct {
	vrx_render_group_t  group;
	vrx_attachment_t    color;
	vrx_logical_phase_t phase;
	vrx_draw_input_t   *first, *last;
	uint64_t            reads;
	bool                ordered;
} vrx_render_input_t;

typedef struct {
	vrx_version_id_t id, previous;
	vrx_origin_t     origin;
	vrx_region_t     extent;
	vrx_allocation_t array;
	uint32_t         request, owner;
} vrx_input_t;

/* Indexed by declaration, with desc.work[i].kind selecting the member. */
typedef union {
	vrx_render_input_t       render;
	vrx_scheduled_dispatch_t dispatch;
	vrx_scheduled_copy_t     copy;
} vrx_work_input_t;

typedef struct vrx_joined {
	vrx_logical_desc_t  desc;
	vrx_work_input_t   *payloads;
	const vrx_input_t **arrays;
	union {
		vrx_name_t   *names;    /* Fresh: work IDs followed by version IDs. */
		vrx_access_t *operands; /* Plan: alias indices, then group operands. */
	};
} vrx_joined_t;

void          *vrx_reject(const char *reason);
size_t         vrx_graph_capacity(const vrx_recording_t *r);
bool           vrx_graph_reset(vrx_recording_t *r, vrx_texture_view_t target);
bool           vrx_recording_join_inputs(vrx_recording_t *r, const vrx_logical_t *definition, const vrx_plan_buffer_t *rules, uint32_t max_operands, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats);
vrx_logical_t *vrx_expand_recording(const vrx_joined_t *joined);
