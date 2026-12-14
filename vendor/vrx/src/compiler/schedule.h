#pragma once

#include "../recording/packet.h"

/* Keys exist only during local ordering. Once ordered, each entry stores
 * its logical interval so batching cannot cross a moved boundary. */
typedef struct {
	const vrx_packet_t *packet;
	union {
		uint64_t key;
		uint32_t interval;
	};
} vrx_entry_t;
_Static_assert(sizeof(vrx_entry_t) == 16, "compact compiler reference");

typedef struct vrx_schedule {
	/* The explicit schedule borrows the sealed declaration order. Each pass
	 * owns a contiguous interval of dense phase indices, including empty ones. */
	const vrx_pass_t *passes;
	uint32_t          pass_count, phase_count;
	vrx_entry_t      *entries, *scratch;
	size_t            capacity, count;
	uint32_t         *offsets;
	uint32_t          phase_capacity;
} vrx_schedule_t;

bool vrx_schedule_gather(vrx_schedule_t *s, const vrx_recording_t *recording, vrx_compile_stats_t *stats);
void vrx_schedule_partition(vrx_schedule_t *s);
void vrx_schedule_free(vrx_schedule_t *schedule);
bool vrx_order_phase(vrx_entry_t *entries, vrx_entry_t *scratch, size_t count, vrx_phase_order_t policy);
