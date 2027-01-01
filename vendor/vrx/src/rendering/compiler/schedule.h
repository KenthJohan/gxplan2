#pragma once

#include "../recording/packet.h"

/* Gather stores state in the upper half and sequence in the lower half.
 * Once an interval is ordered, the first unused scratch entry holds
 * its exclusive end and the proof for state-only batching. */
typedef struct {
	uint32_t end;
	bool     state_batches;
} vrx_interval_t;
/* Live references retain their keys through batch planning. */
typedef struct {
	const vrx_packet_t *packet;
	union {
		uint64_t       key;
		vrx_interval_t interval;
	};
} vrx_entry_t;
_Static_assert(sizeof(vrx_entry_t) == 16, "compact compiler reference");

typedef struct vrx_schedule {
	/* Graph execution assigns one phase per live render group.
	 * Physical passes span consecutive phases, as in explicit frames. */
	const vrx_pass_t       *passes;
	const vrx_phase_desc_t *phases;
	uint32_t                pass_count, phase_count;
	vrx_pass_t             *graph_passes;
	vrx_phase_desc_t       *graph_phases;
	uint32_t                graph_capacity;
	/* Two allocations owned by the schedule. Each ordered phase can
	 * finish in either of its disjoint spans. */
	vrx_entry_t *entries, *scratch;
	size_t       capacity, count;
	uint32_t    *offsets;
	uint32_t     phase_capacity;
	bool         grouped, has_boundaries, has_depth, batchable_layout, single_indexed;
} vrx_schedule_t;

bool vrx_schedule_gather(vrx_schedule_t *s, const vrx_recording_t *recording, vrx_compile_stats_t *stats);
void vrx_schedule_partition(vrx_schedule_t *s);
bool vrx_lower_graph_schedule(vrx_schedule_t *s, const vrx_recording_t *recording, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats);
void vrx_schedule_free(vrx_schedule_t *schedule);

/* Only a state-only proof licenses this cached class after sorting. */
static inline uint32_t vrx_entry_state(const vrx_entry_t *entry)
{
	return entry->key >> 32;
}
