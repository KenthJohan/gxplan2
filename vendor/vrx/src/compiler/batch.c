#include "plan.h"
#include <stdlib.h>

static bool divisible(const vrx_packet_t *packet, const vrx_indexed_packet_t *draw)
{
	return (draw->flags & VRX_GCMD_INDEXED_BATCHABLE) && !(packet->flags & VRX_SIDE_EFFECT);
}

bool vrx_validate_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	const vrx_snapshot_t *snapshot = inputs->snapshot;
	uint32_t              limit    = snapshot->device.max_instances;
	for (uint32_t i = 0; i < phase->count; ++i) {
		const vrx_packet_t *packet = phase->entries[i].packet;
		if (packet->tag == VRX_ARRAY) {
			const vrx_gcmd_array_t *draw = vrx_payload(packet);
			if (!draw->instance_count || draw->instance_count > limit || !vrx_registry_geometry(snapshot, &draw->geometry, false))
				return false;
		} else {
			const vrx_indexed_packet_t *draw = vrx_payload(packet);
			/* Validate useful producer coverage and the stronger typed-slot rule.
			 * The storage identity was authenticated by the generation-bound encoder. */
			vrx_buffer_slice_t matrices = {snapshot->uploads->buffers[VRX_FRAME_STORAGE], draw->matrix_offset, draw->matrix_bytes};
			if (!draw->instance_count || (draw->instance_count > limit && !divisible(packet, draw)) ||
			    (draw->flags & ~(VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS)) ||
			    !vrx_registry_geometry(snapshot, &draw->geometry, true) ||
			    draw->matrix_offset % VRX_TRANSFORM_BYTES || draw->matrix_bytes % VRX_TRANSFORM_BYTES ||
			    draw->instance_count > draw->matrix_bytes / VRX_TRANSFORM_BYTES ||
			    !vrx_uploads_cover(snapshot->uploads, VRX_FRAME_STORAGE, matrices) ||
			    !vrx_transforms_valid(inputs->transforms, draw->matrix_offset / VRX_TRANSFORM_BYTES, draw->matrix_bytes / VRX_TRANSFORM_BYTES))
				return false;
		}
	}
	return true;
}

/* Within one ordered phase only. Bindings come from immutable packets;
 * different matrix ranges are the payload being gathered. */
static bool compatible(const vrx_entry_t *first, const vrx_entry_t *next)
{
	const vrx_packet_t *a = first->packet, *b = next->packet;
	if (first->interval != next->interval || b->tag != VRX_INDEXED ||
	    a->pipeline != b->pipeline || a->material != b->material)
		return false;
	const vrx_indexed_packet_t *x = vrx_payload(a), *y = vrx_payload(b);
	const vrx_geometry_t       *g = &x->geometry, *h = &y->geometry;
	return x->flags == y->flags && divisible(b, y) &&
	       vrx_same_slice(g->vertices, h->vertices) && vrx_same_slice(g->indices, h->indices) &&
	       g->vertex_stride == h->vertex_stride && g->index_format == h->index_format && g->count == h->count;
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

bool vrx_batch_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	const uint32_t limit = inputs->snapshot->device.max_instances;
	uint32_t       i = 0, skip = 0;
	phase->used = phase->combined = phase->table_bytes = 0;
	while (i < phase->count) {
		const vrx_entry_t *first = &phase->entries[i];
		vrx_batch_t        batch = {.first = i, .skip = skip};
		if (first->packet->tag == VRX_ARRAY) {
			const vrx_gcmd_array_t *array = vrx_payload(first->packet);
			batch.instances               = array->instance_count;
			batch.end                     = ++i;
		} else {
			const vrx_indexed_packet_t *draw    = vrx_payload(first->packet);
			bool                        combine = inputs->mode == VRX_COMPILE_OPTIMIZED && divisible(first->packet, draw);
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
			} while (combine && batch.instances < limit && i < phase->count && compatible(first, &phase->entries[i]));
			phase->combined += batch.end - batch.first > 1;
			phase->table_bytes += (uint64_t)batch.instances * sizeof(vrx_instance_record_t);
			if (phase->table_bytes > inputs->snapshot->uploads->limits.storage_bytes)
				return false;
		}
		if (!append(phase, batch))
			return false;
	}
	return true;
}
