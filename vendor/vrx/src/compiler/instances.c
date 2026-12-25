#include "plan.h"
#include <stdlib.h>
#include <string.h>

/* Walk the ordered inputs independently of batch cuts and generated records. */
static void freeze_selections(const vrx_phase_plan_t *phase, vrx_upload_plan_t *plan)
{
	for (uint32_t j = 0; j < phase->count; ++j) {
		const vrx_packet_t *packet = phase->entries[j].packet;
		if (packet->tag == VRX_ARRAY)
			continue;
		const vrx_indexed_packet_t *draw          = vrx_payload(packet);
		plan->selections[plan->selection_count++] = (vrx_selection_t){
		.owner = draw->instance_owner, .logical = !!(draw->flags & VRX_GCMD_INDEXED_LOGICAL_IDS), .count = draw->instance_count, .first = draw->instance_offset, .sequence = packet->sequence};
	}
}

static bool freeze_inputs(const vrx_workspace_t *w, vrx_upload_plan_t *plan, size_t draws)
{
	size_t count = plan->table_count ? w->schedule.count : 0;
	if (count > plan->selection_capacity) {
		if (count > SIZE_MAX / sizeof(vrx_selection_t))
			return false;
		vrx_selection_t *p = realloc(plan->selections, count * sizeof(*p));
		if (!p)
			return false;
		plan->selections         = p;
		plan->selection_capacity = count;
	}
	if (!plan->graph) {
		if (count)
			for (uint32_t i = 0; i < w->schedule.phase_count; ++i)
				freeze_selections(w->phases + i, plan);
		return true;
	}
	if (draws > plan->draw_capacity) {
		if (draws > SIZE_MAX / sizeof(vrx_frozen_draw_t))
			return false;
		vrx_frozen_draw_t *p = realloc(plan->draws, draws * sizeof(*p));
		if (!p)
			return false;
		plan->draws         = p;
		plan->draw_capacity = draws;
	}
	/* Every emitted indexed draw owns one table, even after splitting or
	 * combining inputs. Only the remaining draws need inline models. */
	size_t arrays = draws - plan->table_count;
	if (arrays > plan->model_capacity) {
		if (arrays > SIZE_MAX / sizeof(*plan->models))
			return false;
		void *p = realloc(plan->models, arrays * sizeof(*plan->models));
		if (!p)
			return false;
		plan->models         = p;
		plan->model_capacity = arrays;
	}
	/* Graph lowering assigns one ordered phase per live render group.
	 * Publish both counts even when the group has no indexed inputs. */
	uint32_t phase = 0;
	for (uint32_t i = 0; i < plan->operation_count; ++i) {
		vrx_operation_t *op = plan->operations + i;
		if (op->kind != VRX_WORK_RENDER)
			continue;
		const vrx_phase_plan_t *p = w->phases + phase++;
		if (count)
			freeze_selections(p, plan);
		for (size_t j = 0; j < p->used; ++j) {
			const vrx_batch_t  *batch       = p->batches + j;
			const vrx_packet_t *packet      = p->entries[batch->first].packet;
			plan->draws[plan->draw_count++] = (vrx_frozen_draw_t){*vrx_packet_geometry(packet), batch->instances, packet->pipeline, packet->material};
			if (packet->tag == VRX_ARRAY) {
				const vrx_gcmd_array_t *array = vrx_payload(packet);
				memcpy(plan->models[plan->model_count++], array->model_matrix, sizeof(array->model_matrix));
			}
		}
		op->render.draws         = p->used;
		op->render.selection_end = plan->selection_count;
	}
	return true;
}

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
	vrx_reservation_t base;
	if (tables && !vrx_reserve_instances(ring, tables, bytes, &base))
		return false;
	if (!freeze_inputs(w, ring->uploads, draws))
		return false;
	if (!tables)
		return true;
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
static bool generated(const vrx_snapshot_t *snapshot, const vrx_packet_t *packet, uint32_t offset)
{
	const vrx_device_t   *device = &snapshot->device;
	vrx_pipeline_inputs_t inputs;
	vrx_owner_cache_t     range = {0};
	return device->pipeline(device->context, packet->pipeline, &inputs) &&
	       vrx_instance_range(snapshot->uploads, inputs.instances, ((const vrx_indexed_packet_t *)vrx_payload(packet))->instance_owner, offset, &range);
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
			uint32_t stride = ring->uploads->owners[draw->instance_owner - 1].layout.stride;
			for (uint32_t k = 0; k < count; ++k) {
				vrx_instance_record_t record = {.byte_offset = draw->instance_offset + (local + k) * stride};
				if (draw->flags & VRX_GCMD_INDEXED_LOGICAL_IDS) {
					record.sequence = packet->sequence;
					record.local_id = local + k;
				}
#ifdef VRX_BENCH_CHECK_GENERATION
				if (!generated(snapshot, packet, record.byte_offset))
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
		uint32_t                    offset   = draw->instance_offset;
		uint32_t                    sequence = (draw->flags & VRX_GCMD_INDEXED_LOGICAL_IDS) ? packet->sequence : 0;
#ifdef VRX_BENCH_CHECK_GENERATION
		if (!generated(snapshot, packet, offset))
			return false;
#endif
		out[i] = (vrx_instance_record_t){.byte_offset = offset, .sequence = sequence};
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
