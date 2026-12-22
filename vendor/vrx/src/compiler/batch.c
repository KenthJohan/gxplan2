#include "plan.h"
#include <stdlib.h>

/* Within one ordered phase only. Bindings come from immutable packets;
 * different instance ranges are the payload being gathered. */
static bool compatible(const vrx_entry_t *first, const vrx_entry_t *next)
{
	const vrx_packet_t *a = first->packet, *b = next->packet;
	if (b->tag != VRX_INDEXED ||
	    a->pipeline != b->pipeline || a->material != b->material)
		return false;
	const vrx_indexed_packet_t *x = vrx_payload(a), *y = vrx_payload(b);
	return x->flags == y->flags && vrx_divisible(b, y) && vrx_same_geometry(&x->geometry, &y->geometry);
}

static bool append(vrx_phase_plan_t *phase, vrx_batch_t batch)
{
	if (phase->used == phase->capacity) {
		size_t capacity = phase->capacity ? phase->capacity * 2 : 8;
		if (capacity > SIZE_MAX / sizeof(vrx_batch_t))
			return false;
		vrx_batch_t *p = realloc(phase->batches, capacity * sizeof(*p));
		if (!p)
			return false;
		phase->batches  = p;
		phase->capacity = capacity;
	}
	phase->batches[phase->used++] = batch;
	return true;
}

static bool build(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	const uint32_t limit = inputs->snapshot->device.max_instances;
	uint32_t       i = 0, skip = 0;
	vrx_interval_t interval = {0};
	phase->used = phase->combined = phase->tables = phase->table_bytes = 0;
	while (i < phase->count) {
		if (i == interval.end)
			interval = phase->scratch[i].interval;
		const vrx_entry_t *first = &phase->entries[i];
		vrx_batch_t        batch = {.first = i, .skip = skip};
		if (first->packet->tag == VRX_ARRAY) {
			const vrx_gcmd_array_t *array = vrx_payload(first->packet);
			batch.request                 = UINT32_MAX;
			batch.instances               = array->instance_count;
			batch.end                     = ++i;
		} else {
			if (interval.state_batches) {
				/* One instance per packet, one geometry and layout, no
				 * internal effects or cuts. Only adjacent runs may merge. */
				uint32_t state = first->key >> 32;
				do {
					++i;
				} while (i < interval.end && i - batch.first < limit && phase->entries[i].key >> 32 == state);
				batch.end       = i;
				batch.instances = i - batch.first;
			} else {
				const vrx_indexed_packet_t *draw    = vrx_payload(first->packet);
				bool                        combine = inputs->mode == VRX_COMPILE_OPTIMIZED && vrx_divisible(first->packet, draw);
				do {
					const vrx_indexed_packet_t *input     = vrx_payload(phase->entries[i].packet);
					uint32_t                    remaining = input->instance_count - skip;
					uint32_t                    available = limit - batch.instances;
					batch.end                             = i + 1;
					if (remaining > available) {
						skip += available;
						batch.instances = limit;
						break;
					}
					batch.instances += remaining;
					++i;
					skip = 0;
				} while (combine && batch.instances < limit && i < interval.end && compatible(first, &phase->entries[i]));
			}
			phase->combined += batch.end - batch.first > 1;
			uint64_t bytes = (uint64_t)batch.instances * sizeof(vrx_instance_record_t);
			if (bytes > inputs->snapshot->uploads->limits.storage_bytes - phase->table_bytes)
				return false;
			phase->table_bytes += bytes;
			++phase->tables;
		}
		if (!append(phase, batch))
			return false;
	}
	return true;
}

/* Avoid concurrent updates to adjacent plan headers on the same cache
 * line. Publish even on failure because realloc can change ownership. */
bool vrx_batch_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	vrx_phase_plan_t result = *phase;
	bool             ok     = build(&result, inputs);
	*phase                  = result;
	return ok;
}
