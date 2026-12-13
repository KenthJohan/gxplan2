#include "plan.h"

/* This is the only phase assembly step which advances shared heads.
 * The request is both the destination assignment and the source mapping. */
bool vrx_allocate_tables(vrx_workspace_t *w, vrx_gring_allocator_t *ring, vrx_compile_stats_t *stats)
{
	for (uint32_t p = 0; p < w->schedule.pass_count; ++p) {
		const vrx_pass_t *pass = w->schedule.passes + p;
		for (uint32_t i = 0; i < pass->phase_count; ++i) {
			vrx_phase_plan_t *phase = w->phases + pass->first_phase + i;
			stats->batches += phase->combined;
			stats->peak_bytes += phase->used * sizeof(vrx_batch_t);
			if (phase->table_bytes > ring->uploads->limits.storage_bytes - ring->uploads->used.destination[VRX_FRAME_STORAGE])
				return false;
			for (size_t j = 0; j < phase->used; ++j) {
				vrx_batch_t *b = phase->batches + j;
				if (phase->entries[b->first].packet->tag == VRX_ARRAY)
					continue;
				if (!vrx_reserve_instances(ring, b->instances * sizeof(vrx_instance_record_t), &b->request))
					return false;
			}
		}
	}
	return true;
}

void vrx_gather_instances(const vrx_phase_plan_t *phase, const vrx_gring_allocator_t *ring)
{
	for (size_t i = 0; i < phase->used; ++i) {
		const vrx_batch_t *b = phase->batches + i;
		if (phase->entries[b->first].packet->tag == VRX_ARRAY)
			continue;
		const vrx_upload_request_t *table     = &ring->uploads->requests[b->request];
		vrx_instance_record_t      *out       = (void *)(ring->mapped_base + table->source_offset);
		uint32_t                    remaining = b->instances;
		for (uint32_t j = b->first; j < b->end; ++j) {
			const vrx_packet_t         *packet = phase->entries[j].packet;
			const vrx_indexed_packet_t *draw   = vrx_payload(packet);
			uint32_t                    local  = j == b->first ? b->skip : 0;
			uint32_t                    count  = draw->instance_count - local;
			if (count > remaining)
				count = remaining;
			uint32_t base = draw->matrix_offset / VRX_TRANSFORM_BYTES;
			for (uint32_t k = 0; k < count; ++k) {
				vrx_instance_record_t record = {.index = base + local + k};
				if (draw->flags & VRX_GCMD_INDEXED_LOGICAL_IDS) {
					record.sequence = packet->sequence;
					record.local_id = local + k;
				}
				*out++ = record;
			}
			remaining -= count;
		}
	}
}
