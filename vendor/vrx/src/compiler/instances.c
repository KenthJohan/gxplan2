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

/* Locate the first owned batch. General batches (including multiple
 * splits of one input) belong to the job owning their first packet.
 * In state runs each packet contributes exactly one record, so even
 * a single large batch can be divided at arbitrary packet offsets. */
static size_t first_batch(const vrx_phase_plan_t *phase, uint32_t first, bool state_batches)
{
	size_t lo = 0, hi = phase->used;
	while (lo < hi) {
		size_t             mid = lo + (hi - lo) / 2;
		const vrx_batch_t *b   = phase->batches + mid;
		if (state_batches ? b->end <= first : b->first < first)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

static void fill(const vrx_phase_plan_t *phase, const vrx_gring_allocator_t *ring, uint32_t first, uint32_t end, bool state_batches)
{
	size_t start = first ? first_batch(phase, first, state_batches) : 0;
	for (size_t i = start; i < phase->used; ++i) {
		const vrx_batch_t *b = phase->batches + i;
		if (b->first >= end)
			break;
		if (phase->entries[b->first].packet->tag == VRX_ARRAY)
			continue;
		const vrx_upload_request_t *table     = &ring->uploads->requests[b->request];
		vrx_instance_record_t      *out       = (void *)(ring->mapped_base + table->source_offset);
		uint32_t                    remaining = b->instances;
		uint32_t                    begin = b->first, stop = b->end;
		if (state_batches) {
			if (first > begin) {
				out += first - begin;
				begin = first;
			}
			if (end < stop)
				stop = end;
		}
		for (uint32_t j = begin; j < stop; ++j) {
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

void vrx_gather_instances(const vrx_workspace_t *w, const vrx_gring_allocator_t *ring, uint32_t first, uint32_t end, bool state_batches)
{
	const vrx_schedule_t *s = &w->schedule;
	for (uint32_t p = 0; p < s->phase_count && s->offsets[p] < end; ++p) {
		uint32_t offset = s->offsets[p];
		if (s->offsets[p + 1] > first)
			fill(&w->phases[p], ring, first > offset ? first - offset : 0, end - offset, state_batches);
	}
}
