#pragma once
#include "plan.h"
#include "../../work/scheduling/runs.h"

/* Production and trial builds supply batch_entry and take_batch.
 * A key borrows an immutable entry in the supplied order. */
typedef const vrx_entry_t *work_key;
typedef struct {
	const batch_order *order;
	bool               state, combine;
} work_input;

typedef struct {
	batch_output *out;
	uint32_t      budget;
} work_sink;

static inline bool work_next(work_input *input, size_t i, size_t offset, work_key *key, work_run *run)
{
	(void)offset; /* Each packet has just one run. */
	*key = batch_entry(input->order, i);
	if (input->state) {
		*run = (work_run){.records = 1, .width = 1};
		return true;
	}
	const vrx_packet_t *p = (*key)->packet;
	uint32_t            n;
	bool                divisible = false;
	if (p->tag == VRX_ARRAY) {
		const vrx_gcmd_array_t *array = vrx_payload(p);
		n                             = array->instance_count;
	} else {
		const vrx_indexed_packet_t *draw = vrx_payload(p);
		n                                = draw->instance_count;
		divisible                        = vrx_divisible(p, draw);
	}
	*run = (work_run){.records = n, .width = divisible ? 1 : n, .before = !divisible || !input->combine, .after = !divisible};
	return true;
}

static inline bool work_equal(const work_input *input, work_key a, work_key b)
{
	return input->state ? vrx_entry_state(a) == vrx_entry_state(b) : !vrx_compare_class(a->packet, b->packet);
}

/* Keep the budget and append together after layout specialization.
 * Work bounds positions by the interval and count by max_instances. */
WORK_SCAN_INLINE bool work_accept(work_sink *sink, work_key head, work_range range)
{
	const vrx_packet_t *p     = head->packet;
	vrx_batch_t         batch = {.first = range.first, .end = range.end, .skip = range.skip, .instances = range.count};
	if (p->tag == VRX_ARRAY || (p->flags & VRX_PACKET_GENERATED)) {
		batch.request = UINT32_MAX;
	} else {
		uint64_t bytes = (uint64_t)batch.instances * sizeof(vrx_instance_record_t);
		if (bytes > sink->budget - sink->out->table_bytes)
			return false;
		sink->out->table_bytes += bytes;
	}
	return take_batch(sink->out, p, batch);
}

#include "../../work/scheduling/prefix.h"

static inline bool vrx_batch_interval(vrx_batch_limits_t limits, const batch_order *order,
uint32_t first, vrx_interval_t interval, batch_output *out)
{
	work_sink sink = {out, limits.storage_bytes};
	if (interval.state_batches) {
		work_input units = {.order = order, .state = true, .combine = true};
		return work_scan(&units, first, interval.end, limits.max_instances, &sink).ok;
	}
	work_input packets = {.order = order, .combine = limits.combine};
	return work_scan(&packets, first, interval.end, limits.max_instances, &sink).ok;
}
