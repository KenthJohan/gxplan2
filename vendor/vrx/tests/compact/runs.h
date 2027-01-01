#pragma once
/* Private variant only. Format is part of claiming the generation. */
#include "recording/declarations.h"

typedef enum { VRX_PACKETS,
	VRX_RUNS } vrx_format_t;

typedef struct {
	vrx_format_t              format;
	const vrx_frame_desc_t   *passes; /* Exactly one of passes or graph. */
	const vrx_texture_view_t *graph;
	vrx_execution_plan_t     *plan;
	uint32_t                  choice;
} vrx_recording_desc_t;

bool vrx_begin_recording(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, vrx_recording_desc_t input);

typedef struct {
	uint32_t sequence, first, count;
} Member;

typedef struct {
	const Member *members;
	uint32_t      length;
	bool          distributed;
} RunInput;

bool vrx_encoder_run(vrx_encoder_t e, vrx_draw_t meta, const vrx_gcmd_indexed_t *cmd, RunInput input);
bool vrx_graph_draw_run(vrx_encoder_t e, const vrx_graph_indexed_t *draw, RunInput input);

/* A direct indexed header bounds a typed slice. Its members select
 * relative element ranges. The compiler resolves stride from the owner. */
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

static inline bool uses_runs(const vrx_recording_t *r)
{
	return r->draw_generation[VRX_RUNS] != 0;
}

/* Publish only inside a successful typed reservation, including its tail. */
void run_store(vrx_indexed_packet_t *draw, RunInput input);
