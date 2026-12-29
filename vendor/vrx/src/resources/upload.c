#include "upload.h"
#include "versions.h"
#include <string.h>

void vrx_uploads_prepare(vrx_upload_plan_t *plan, bool index_ranges)
{
	if (plan->state == VRX_RECORDING)
		plan->producers = plan->used;
	vrx_uploads_rollback(plan);
	memset(plan->range_count, 0, sizeof(plan->range_count));
	/* Draw bindings and graph operands need useful ranges. For explicit
	 * uploads alone, validation consumes the ordered log directly. */
	if (!index_ranges)
		return;

	/* Per-arena useful intervals are sorted by construction. A physical
	 * copy may include tail bytes, but a draw must never claim those. */
	uint32_t counts[VRX_FRAME_ARENAS] = {0};
	for (uint32_t i = 0; i < plan->producers.count; ++i)
		++counts[plan->requests[i].arena];
	uint32_t start = 0;
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i) {
		plan->range_start[i] = start;
		start += counts[i];
	}
	for (uint32_t i = 0; i < plan->producers.count; ++i) {
		const vrx_upload_request_t *r      = &plan->requests[i];
		uint32_t                   *count  = &plan->range_count[r->arena];
		vrx_useful_range_t         *ranges = plan->ranges + plan->range_start[r->arena];
		if (*count && ranges[*count - 1].end == r->destination_offset)
			ranges[*count - 1].end += r->bytes;
		else
			ranges[(*count)++] = (vrx_useful_range_t){r->destination_offset, r->destination_offset + r->bytes};
	}
}

void vrx_uploads_rollback(vrx_upload_plan_t *plan)
{
	memset(plan->tables, 0, sizeof(plan->tables));
	plan->indirect_count = 0;
	plan->draw_count = plan->model_count = plan->selection_count = 0;
	plan->operation_count = plan->render_count = 0;
	plan->table_count = plan->table_bytes = 0;
	plan->ordered                         = 0;
	plan->used                            = plan->producers;
	plan->state                           = VRX_SEALED;
}

/* Partition by independent buffer only. A stable permutation leaves
 * every overlap ordered and all producer and table indices immutable. */
static void group_producers(vrx_upload_plan_t *plan)
{
	uint32_t n      = plan->producers.count;
	unsigned active = 0;
	for (unsigned a = 0; a < VRX_FRAME_ARENAS; ++a)
		active += plan->producers.destination[a] != 0;
	if (active < 2)
		return;
	for (unsigned a = 0; a < VRX_FRAME_ARENAS; ++a) {
		if (!plan->producers.destination[a])
			continue;
		for (uint32_t i = 0; i < n; ++i)
			if (plan->requests[i].arena == a)
				plan->order[plan->ordered++] = i;
	}
}

bool vrx_uploads_freeze(vrx_upload_plan_t *plan, bool group)
{
	if (plan->revision == UINT64_MAX)
		return false;
	if (!vrx_uploads_empty(plan) && group && plan->partitioned)
		group_producers(plan);
	++plan->revision;
	plan->state = VRX_FROZEN;
	return true;
}

uint32_t vrx_uploads_occupied(const vrx_upload_plan_t *plan)
{
	if (!plan->partitioned)
		return plan->used.staging;
	uint32_t bytes = 0;
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i)
		bytes += plan->used.destination[i];
	return bytes;
}

uint64_t vrx_uploads_working_bytes(const vrx_upload_plan_t *plan)
{
	uint64_t bytes = (uint64_t)plan->used.count * sizeof(*plan->requests) + (uint64_t)plan->ordered * sizeof(*plan->order);
	bytes += (uint64_t)plan->draw_count * sizeof(*plan->draws);
	bytes += (uint64_t)plan->indirect_count * sizeof(*plan->indirect);
	bytes += (uint64_t)plan->model_count * sizeof(*plan->models);
	bytes += (uint64_t)plan->selection_count * sizeof(*plan->selections);
	bytes += (uint64_t)plan->used.owners * sizeof(*plan->owners);
	if (plan->graph)
		bytes += (uint64_t)plan->operation_count * sizeof(*plan->operations);
	bytes += vrx_uploads_occupied(plan);
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i)
		bytes += (uint64_t)plan->range_count[i] * sizeof(*plan->ranges);
	return bytes;
}

bool vrx_uploads_cover(const vrx_upload_plan_t *plan, vrx_frame_arena_t arena, vrx_buffer_slice_t slice)
{
	uint32_t lo = plan->range_start[arena], hi = lo + plan->range_count[arena];
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (slice.byte_offset < plan->ranges[mid].start)
			hi = mid;
		else if (slice.byte_offset >= plan->ranges[mid].end)
			lo = mid + 1;
		else
			return slice.byte_size <= plan->ranges[mid].end - slice.byte_offset;
	}
	return false;
}

bool vrx_uploads_match(const vrx_gring_allocator_t *ring, uint32_t *next,
uint64_t generation, uint32_t source_offset, vrx_buffer_slice_t destination)
{
	const vrx_upload_plan_t *plan = ring->uploads;
	uint32_t                 size = destination.byte_size;
	uint32_t                 dst  = destination.byte_offset;
	if (generation != ring->generation || !size || ((source_offset | dst | size) & 3u) ||
	    source_offset > plan->used.staging || size > plan->used.staging - source_offset ||
	    *next >= plan->used.count)
		return false;
	vrx_frame_arena_t arena = vrx_transfer_request(plan, *next)->arena;
	uint32_t          base  = ring->frame_index * vrx_frame_capacity(&plan->limits, arena);
	uint32_t          end   = base + plan->used.destination[arena];
	if (destination.buffer.id != plan->buffers[arena].id ||
	    dst < base || dst > end || size > end - dst)
		return false;

	/* Match the ordered byte mapping, independent of compiler merge policy.
	 * A copy can consume multiple whole requests, never part of a request. */
	while (size) {
		if (*next == plan->used.count)
			return false;
		const vrx_upload_request_t *request = vrx_transfer_request(plan, *next);
		uint32_t                    bytes   = vrx_transfer_bytes(request->bytes);
		if (request->arena != arena || request->source_offset != source_offset ||
		    request->destination_offset != dst || bytes > size)
			return false;
		++*next;
		source_offset += bytes;
		dst += bytes;
		size -= bytes;
	}
	return true;
}

/* The original request index survives copy coalescing, grouping and
 * placement. Validate against that log, never a physical copy index. */
static bool describe(const vrx_gring_allocator_t *ring, uint64_t generation, uint64_t revision,
uint32_t index, vrx_version_id_t id, vrx_version_t *out)
{
	if (!ring || !ring->mapped_base || ring->generation != generation)
		return false;
	const vrx_upload_plan_t *plan = ring->uploads;
	/* Revision zero describes only the immutable producer prefix. A
	 * frozen list, including its producer snapshots, owns its revision. */
	uint32_t producers = plan->state == VRX_RECORDING ? plan->used.count : plan->producers.count;
	if (revision) {
		if (plan->state != VRX_FROZEN || vrx_uploads_empty(plan) || plan->revision != revision || index >= plan->used.count)
			return false;
	} else if (plan->state < VRX_RECORDING || index >= producers)
		return false;
	const vrx_upload_request_t *r = plan->requests + index;
	*out                          = (vrx_version_t){
	                         .id     = id,
	                         .origin = index < producers ? VRX_HOST_WRITE : VRX_GENERATED_WRITE,
	                         .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {plan->buffers[r->arena], r->destination_offset, r->bytes}},
	                         .write  = {ring, generation, revision, ring->frame_index, index, r->source_offset, vrx_transfer_bytes(r->bytes)}};
	return true;
}

bool vrx_upload_version(const vrx_t2cmd_list_t *list, uint32_t request, vrx_version_id_t id, vrx_version_t *out)
{
	return list && list->plan_revision && id && out && describe(list->ring, list->generation, list->plan_revision, request, id, out);
}

bool vrx_producer_version(const vrx_gring_allocator_t *ring, uint64_t generation, uint32_t request, vrx_version_id_t id, vrx_version_t *out)
{
	return id && out && describe(ring, generation, 0, request, id, out);
}

bool vrx_upload_version_current(const vrx_version_t *v)
{
	const vrx_frame_write_t *w = &v->write;
	vrx_version_t            current;
	if (!describe(w->ring, w->generation, w->revision, w->request, v->id, &current))
		return false;
	vrx_buffer_slice_t a = v->extent.buffer, b = current.extent.buffer;
	return v->origin == current.origin && v->extent.kind == VRX_BUFFER_RANGE &&
	       a.buffer.id == b.buffer.id && a.byte_offset == b.byte_offset && a.byte_size == b.byte_size &&
	       w->slot == current.write.slot && w->source == current.write.source &&
	       w->initialized_bytes == current.write.initialized_bytes;
}
