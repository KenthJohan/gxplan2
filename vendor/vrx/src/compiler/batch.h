#pragma once
#include "plan.h"

static inline bool vrx_charge_table(uint32_t *used, uint32_t limit, uint32_t instances)
{
	uint64_t bytes = (uint64_t)instances * sizeof(vrx_instance_record_t);
	if (bytes > limit - *used)
		return false;
	*used += bytes;
	return true;
}

/* Supply a typed order with batch_entry(order, i) and an output with
 * table_bytes and take_batch(output, packet, batch). Positions are dense
 * within the supplied interval. No trial needs a phase or an output array. */
static inline bool vrx_walk_batches(vrx_batch_limits_t limits, const batch_order *order,
uint32_t first, vrx_interval_t interval, batch_output *out)
{
	const uint32_t limit = limits.max_instances;
	uint32_t       i = first, skip = 0;
	while (i < interval.end) {
		const vrx_entry_t  *entry = batch_entry(order, i);
		const vrx_packet_t *p     = entry->packet;
		vrx_batch_t         batch = {.first = i, .skip = skip};
		if (p->tag == VRX_ARRAY || (p->flags & VRX_PACKET_GENERATED)) {
			/* Validation proved one indivisible draw. Neither uses a host table. */
			batch.request   = UINT32_MAX;
			batch.instances = p->tag == VRX_ARRAY ? ((const vrx_gcmd_array_t *)vrx_payload(p))->instance_count :
			                                        ((const vrx_indexed_packet_t *)vrx_payload(p))->instance_count;
			batch.end       = ++i;
		} else {
			if (interval.state_batches) {
				/* Unit packets with a common layout. Only state can vary. */
				uint32_t state = vrx_entry_state(entry);
				do {
					++i;
				} while (i < interval.end && i - batch.first < limit && vrx_entry_state(batch_entry(order, i)) == state);
				batch.end       = i;
				batch.instances = i - batch.first;
			} else {
				const vrx_indexed_packet_t *draw    = vrx_payload(p);
				bool                        combine = limits.combine && vrx_divisible(p, draw);
				for (;;) {
					uint32_t remaining = draw->instance_count - skip;
					uint32_t available = limit - batch.instances;
					batch.end          = i + 1;
					if (remaining > available) {
						skip += available;
						batch.instances = limit;
						break;
					}
					batch.instances += remaining;
					++i;
					skip = 0;
					if (!combine || batch.instances == limit || i == interval.end)
						break;
					const vrx_packet_t *next = batch_entry(order, i)->packet;
					if (next->tag != VRX_INDEXED || !vrx_divisible(next, vrx_payload(next)) || vrx_compare_class(p, next))
						break;
					draw = vrx_payload(next);
				}
			}
			if (!vrx_charge_table(&out->table_bytes, limits.storage_bytes, batch.instances))
				return false;
		}
		if (!take_batch(out, p, batch))
			return false;
	}
	return true;
}
