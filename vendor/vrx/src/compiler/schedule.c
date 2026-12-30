#include "schedule.h"
#include "../core/array.h"
#include <stdlib.h>
#include <string.h>

void vrx_schedule_free(vrx_schedule_t *s)
{
	free(s->entries);
	free(s->scratch);
	free(s->offsets);
	free(s->graph_passes);
	free(s->graph_phases);
}

static bool reserve(vrx_schedule_t *s, size_t count, uint32_t phases)
{
	if (count > s->capacity) {
		if (count > SIZE_MAX / sizeof(vrx_entry_t))
			return false;
		vrx_entry_t *entries = malloc(count * sizeof(*entries));
		vrx_entry_t *scratch = malloc(count * sizeof(*scratch));
		if (!entries || !scratch) {
			free(entries);
			free(scratch);
			return false;
		}
		free(s->entries);
		free(s->scratch);
		s->entries  = entries;
		s->scratch  = scratch;
		s->capacity = count;
	}
	vrx_array_result_t offsets = vrx_array_reserve(s->offsets, &s->phase_capacity, phases, 1, sizeof(*s->offsets));
	if (offsets.error)
		return false;
	s->offsets = offsets.data;
	s->count   = count;
	return true;
}

/* Offsets start in declaration order. Keep contiguous input in place.
 * Otherwise turn exclusive ends into starts with a stable backward scatter. */
void vrx_schedule_partition(vrx_schedule_t *s)
{
	uint32_t  phases  = s->phase_count;
	uint32_t *offsets = s->offsets;
	if (phases <= 1) {
		offsets[0]      = 0;
		offsets[phases] = s->count;
		return;
	}
	uint32_t next = 0;
	for (uint32_t p = 0; p < phases; ++p) {
		uint32_t n = offsets[p];
		offsets[p] = s->grouped ? next : next + n;
		next += n;
	}
	offsets[phases] = next;
	if (s->grouped)
		return;
	for (size_t i = s->count; i > 0; --i) {
		vrx_entry_t e                          = s->entries[i - 1];
		s->scratch[--offsets[e.packet->group]] = e;
	}
	vrx_entry_t *tmp = s->entries;
	s->entries       = s->scratch;
	s->scratch       = tmp;
}

bool vrx_schedule_gather(vrx_schedule_t *s, const vrx_recording_t *r, vrx_compile_stats_t *stats)
{
	size_t count = 0;
	for (size_t i = 0; i < r->limits.workers; ++i) {
		count += r->workers[i].count;
		stats->t1_bytes += r->workers[i].bytes;
	}
	if (!reserve(s, count, r->group_count))
		return false;
	s->passes          = r->passes;
	s->phases          = r->phases;
	s->pass_count      = r->pass_count;
	s->phase_count     = r->group_count;
	stats->input_draws = count;
	stats->peak_bytes += stats->t1_bytes + 2ull * count * sizeof(vrx_entry_t) + (r->group_count + 1) * sizeof(uint32_t);

	vrx_entry_t *out       = s->entries;
	bool         partition = r->group_count > 1;
	if (partition)
		memset(s->offsets, 0, r->group_count * sizeof(*s->offsets));
	uint32_t common_flags = UINT32_MAX, layout_flags = 0, instance_counts = 0;
	uint32_t previous = 0, flags = 0, depth = 0;
	bool     grouped = true;
	for (size_t i = 0; i < r->limits.workers; ++i) {
		const vrx_worker_t *w       = r->workers + i;
		const uint8_t      *cursor  = w->arena;
		bool                uniform = vrx_worker_direct_indexed(w);
		for (uint32_t j = 0; j < w->count; ++j) {
			const vrx_packet_t *packet = (const vrx_packet_t *)cursor;
			uint32_t            state  = ((uint32_t)packet->pipeline << 16) | packet->material;
			*out++                     = (vrx_entry_t){.packet = packet, .key = ((uint64_t)state << 32) | packet->sequence};
			flags |= packet->flags & (VRX_SIDE_EFFECT | VRX_BOUNDARY_BEFORE);
			if (uniform || packet->tag == VRX_INDEXED) {
				const vrx_indexed_packet_t *draw = vrx_payload(packet);
				common_flags &= draw->flags;
				layout_flags |= draw->flags;
				instance_counts |= draw->instance_count;
			} else {
				instance_counts = UINT32_MAX;
			}
			depth |= packet->depth;
			if (partition) {
				grouped &= packet->group >= previous;
				previous = packet->group;
				++s->offsets[packet->group];
			}
			if (uniform)
				cursor += sizeof(*packet) + sizeof(vrx_indexed_packet_t);
			else {
				cursor += sizeof(*packet) + (packet->tag == VRX_INDEXED ? sizeof(vrx_indexed_packet_t) : sizeof(vrx_gcmd_array_t));
				if (packet->flags & VRX_PACKET_INDIRECT)
					cursor += sizeof(vrx_argument_input_t);
			}
		}
	}
	/* Validation checks counts and identifies all-indexed frames. Equal AND/OR proves every indexed layout agrees. */
	s->single_indexed   = instance_counts == 1;
	s->batchable_layout = s->single_indexed && common_flags == layout_flags && (common_flags & VRX_GCMD_INDEXED_BATCHABLE);
	s->grouped          = grouped;
	s->has_boundaries   = flags != 0;
	s->has_depth        = depth != 0;
	return true;
}
