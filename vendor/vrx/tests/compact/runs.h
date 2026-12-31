#pragma once
/* Private optimized direct frames. One header owns an entire ordered
 * run. Coordinates are relative to its typed slice, not to the arena. */
#include "recording/graph.h"
#include "compiler/plan.h"

typedef struct {
	uint32_t sequence, first, count;
} Member;

typedef struct {
	uint32_t length, stride;
	Member   members[];
} Run;

enum { RUN_PACKET = 4,
	DISTRIBUTED   = 8 };

static inline size_t run_bytes(uint32_t n)
{
	return (sizeof(Run) + (size_t)n * sizeof(Member) + 7) & ~(size_t)7;
}

static inline const Run *run_of(const vrx_packet_t *p)
{
	return (const void *)((const vrx_indexed_packet_t *)vrx_payload(p) + 1);
}

static inline vrx_buffer_slice_t run_read(const vrx_draw_input_t *in, uint32_t i)
{
	const vrx_indexed_packet_t *draw = vrx_payload(in->packet);
	const Run                  *run  = run_of(in->packet);
	Member                      m    = run->members[i];
	return (vrx_buffer_slice_t){in->instance_buffer, draw->instance_offset + m.first * run->stride, m.count * run->stride};
}

bool           run_record(vrx_encoder_t encoder, const vrx_graph_indexed_t *graph, vrx_draw_t meta,
          const vrx_gcmd_indexed_t *cmd, const Member *members, uint32_t length, bool distributed);
bool           run_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list);
vrx_logical_t *run_expand(const vrx_joined_t *joined);
bool           run_order(const vrx_phase_plan_t *phase, uint64_t *next);
bool           run_instances(const vrx_workspace_t *workspace, const vrx_gring_allocator_t *ring);
bool           run_resolve(vrx_packet_t *p, const vrx_recording_t *r, size_t remaining);
