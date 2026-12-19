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
	/* The explicit schedule borrows the sealed declaration order. Each pass
	 * owns a contiguous interval of dense phase indices, including empty ones. */
	const vrx_pass_t *passes;
	uint32_t          pass_count, phase_count;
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
void vrx_schedule_free(vrx_schedule_t *schedule);
