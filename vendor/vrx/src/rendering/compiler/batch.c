#include "plan.h"
#include "../../core/array.h"

typedef vrx_entry_t      batch_order;
typedef vrx_phase_plan_t batch_output;

static inline const vrx_entry_t *batch_entry(const batch_order *order, uint32_t i)
{
	return order + i;
}

static inline bool take_batch(batch_output *phase, const vrx_packet_t *packet, vrx_batch_t batch)
{
	if (batch.request != UINT32_MAX) {
		phase->combined += batch.end - batch.first > 1;
		++phase->tables;
	} else if (packet->flags & VRX_PACKET_GENERATED) {
		++phase->generated;
	}
	vrx_array_result_t batches = vrx_array_grow(phase->batches, &phase->capacity, phase->used, 8, sizeof(*phase->batches));
	if (batches.error)
		return false;
	phase->batches                = batches.data;
	phase->batches[phase->used++] = batch;
	return true;
}

#include "batch.h"

static bool build(vrx_phase_plan_t *phase, vrx_batch_limits_t limits)
{
	phase->used = phase->generated = phase->combined = phase->tables = phase->table_bytes = 0;
	for (uint32_t first = 0; first < phase->count;) {
		vrx_interval_t interval = phase->scratch[first].interval;
		if (!vrx_batch_interval(limits, phase->entries, first, interval, phase))
			return false;
		first = interval.end;
	}
	return true;
}

/* Avoid concurrent updates to adjacent plan headers on the same cache
 * line. Publish even on failure because realloc can change ownership. */
bool vrx_batch_phase(vrx_phase_plan_t *phase, vrx_batch_limits_t limits)
{
	vrx_phase_plan_t result = *phase;
	bool             ok     = build(&result, limits);
	*phase                  = result;
	return ok;
}
