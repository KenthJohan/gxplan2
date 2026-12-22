#include "plan.h"

/* This is the only phase assembly step which advances shared heads.
 * The request is both the destination assignment and the source mapping. */
bool vrx_allocate_tables(vrx_workspace_t *w, vrx_gring_allocator_t *ring, vrx_compile_stats_t *stats)
{
	uint64_t tables = 0, bytes = 0, draws = 0;
	for (uint32_t i = 0; i < w->schedule.phase_count; ++i) {
		const vrx_phase_plan_t *phase = w->phases + i;
		stats->batches += phase->combined;
		draws += phase->used;
		tables += phase->tables;
		bytes += phase->table_bytes;
	}
	if (draws > UINT32_MAX || bytes > UINT32_MAX)
		return false;
	stats->emitted_draws = draws;
	stats->peak_bytes += draws * sizeof(vrx_batch_t);
	if (!tables)
		return true;
	vrx_reservation_t base;
	if (!vrx_reserve_instances(ring, tables, bytes, &base))
		return false;
	/* Dense phase indices follow the final physical schedule.
	 * All lengths are multiples of the record stride, including splits. */
	vrx_upload_request_t *requests = ring->uploads->requests;
	for (uint32_t i = 0; i < w->schedule.phase_count; ++i) {
		const vrx_phase_plan_t *phase = w->phases + i;
		for (size_t j = 0; j < phase->used; ++j) {
			vrx_batch_t *b = phase->batches + j;
			if (b->request == UINT32_MAX)
				continue;
			uint32_t size        = b->instances * sizeof(vrx_instance_record_t);
			b->request           = base.request++;
			requests[b->request] = (vrx_upload_request_t){VRX_FRAME_STORAGE, base.source, base.destination, size};
			base.source += size;
			base.destination += size;
		}
	}
	return true;
}

/* Locate the first owned batch. General batches (including multiple
 * splits of one input) belong to the job owning their first packet.
 * The single-record path below bypasses batches altogether. */
static size_t first_batch(const vrx_phase_plan_t *phase, uint32_t first)
{
	size_t lo = 0, hi = phase->used;
	while (lo < hi) {
		size_t             mid = lo + (hi - lo) / 2;
		const vrx_batch_t *b   = phase->batches + mid;
		if (b->first < first)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

#ifdef VRX_BENCH_CHECK_GENERATION
static bool generated(const vrx_snapshot_t *snapshot, const vrx_packet_t *packet, uint32_t index)
{
	const vrx_device_t   *device = &snapshot->device;
	vrx_pipeline_inputs_t inputs;
	vrx_useful_range_t    range = {0};
	return device->pipeline(device->context, packet->pipeline, &inputs) &&
	       vrx_matrix_owned(snapshot->uploads, inputs.instances, index, &range);
}
#endif

static bool fill(const vrx_phase_plan_t *phase, const vrx_gring_allocator_t *ring, const vrx_snapshot_t *snapshot, uint32_t first, uint32_t end)
{
	(void)snapshot;
	size_t start = first ? first_batch(phase, first) : 0;
	for (size_t i = start; i < phase->used; ++i) {
		const vrx_batch_t *b = phase->batches + i;
		if (b->first >= end)
			break;
		if (b->request == UINT32_MAX)
			continue;
		const vrx_upload_request_t *table     = &ring->uploads->requests[b->request];
		vrx_instance_record_t      *out       = (void *)vrx_record_address(ring, table->source_offset);
		uint32_t                    remaining = b->instances;
		for (uint32_t j = b->first; j < b->end; ++j) {
			const vrx_packet_t         *packet = phase->entries[j].packet;
			const vrx_indexed_packet_t *draw   = vrx_payload(packet);
			uint32_t                    local  = j == b->first ? b->skip : 0;
			uint32_t                    count  = draw->instance_count - local;
			if (count > remaining)
				count = remaining;
			uint32_t base = draw->instance_offset / VRX_TRANSFORM_BYTES;
			for (uint32_t k = 0; k < count; ++k) {
				vrx_instance_record_t record = {.index = base + local + k};
				if (draw->flags & VRX_GCMD_INDEXED_LOGICAL_IDS) {
					record.sequence = packet->sequence;
					record.local_id = local + k;
				}
#ifdef VRX_BENCH_CHECK_GENERATION
				if (!generated(snapshot, packet, record.index))
					return false;
#endif
				*out++ = record;
			}
			remaining -= count;
		}
		if (remaining)
			return false;
	}
	return true;
}

/* The sealed suffix is dense. When validation and gathering prove
 * one record per packet, its expanded rank is its ordered packet rank
 * regardless of geometry, phase, depth, cut or draw limit. */
static bool single(const vrx_phase_plan_t *phase, const vrx_gring_allocator_t *ring, const vrx_snapshot_t *snapshot, uint32_t first, uint32_t end)
{
	(void)snapshot;
	const vrx_upload_request_t *table = &ring->uploads->requests[phase->batches[0].request];
	vrx_instance_record_t      *out   = (void *)vrx_record_address(ring, table->source_offset);
	for (uint32_t i = first; i < end; i++) {
		const vrx_packet_t         *packet   = phase->entries[i].packet;
		const vrx_indexed_packet_t *draw     = vrx_payload(packet);
		uint32_t                    index    = draw->instance_offset / VRX_TRANSFORM_BYTES;
		uint32_t                    sequence = (draw->flags & VRX_GCMD_INDEXED_LOGICAL_IDS) ? packet->sequence : 0;
#ifdef VRX_BENCH_CHECK_GENERATION
		if (!generated(snapshot, packet, index))
			return false;
#endif
		out[i] = (vrx_instance_record_t){.index = index, .sequence = sequence};
	}
	return true;
}

bool vrx_gather_instances(const vrx_workspace_t *w, const vrx_gring_allocator_t *ring, const vrx_snapshot_t *snapshot, uint32_t first, uint32_t end)
{
	(void)snapshot;
	const vrx_schedule_t *s = &w->schedule;
	for (uint32_t p = 0; p < s->phase_count && s->offsets[p] < end; ++p) {
		uint32_t offset = s->offsets[p], next = s->offsets[p + 1];
		if (next <= first || next == offset)
			continue;
		uint32_t begin = first > offset ? first - offset : 0;
		uint32_t stop  = (end < next ? end : next) - offset;
		bool     ok    = s->single_indexed ? single(w->phases + p, ring, snapshot, begin, stop) :
		                                     fill(w->phases + p, ring, snapshot, begin, stop);
		if (!ok)
			return false;
	}
	return true;
}
