#include "schedule.h"
#include <SDL3/SDL_timer.h>
#include <stdlib.h>
#include <string.h>

void vrx_schedule_free(vrx_schedule_t *s)
{
	if (!s)
		return;
	free(s->entries);
	free(s->scratch);
	free(s->offsets);
	free(s);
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
	if (phases >= s->phase_capacity) {
		uint32_t *offsets = realloc(s->offsets, (phases + 1) * sizeof(*offsets));
		if (!offsets)
			return false;
		s->offsets        = offsets;
		s->phase_capacity = phases + 1;
	}
	s->count = count;
	return true;
}

/* Offsets are in declared pass/phase order. Keep contiguous input in place.
 * Otherwise turn exclusive ends into starts with a stable backward scatter. */
static void partition(vrx_schedule_t *s, uint32_t phases)
{
	uint32_t *offsets = s->offsets;
	offsets[0]        = 0;
	if (phases == 1) {
		offsets[1] = s->count;
		return;
	}
	memset(offsets, 0, phases * sizeof(*offsets));
	bool     grouped  = true;
	uint32_t previous = 0;
	for (size_t i = 0; i < s->count; ++i) {
		uint32_t phase = s->entries[i].packet->phase;
		grouped &= phase >= previous;
		++offsets[phase];
		previous = phase;
	}
	uint32_t next = 0;
	for (uint32_t p = 0; p < phases; ++p) {
		uint32_t n = offsets[p];
		offsets[p] = grouped ? next : next + n;
		next += n;
	}
	offsets[phases] = next;
	if (grouped)
		return;
	for (size_t i = s->count; i > 0; --i) {
		vrx_entry_t e                          = s->entries[i - 1];
		s->scratch[--offsets[e.packet->phase]] = e;
	}
	vrx_entry_t *tmp = s->entries;
	s->entries       = s->scratch;
	s->scratch       = tmp;
}

bool vrx_schedule_build(vrx_t2cmd_list_t *list, const vrx_recording_t *r)
{
	uint64_t start = SDL_GetTicksNS();
	if (!list->schedule)
		list->schedule = calloc(1, sizeof(*list->schedule));
	vrx_schedule_t      *s     = list->schedule;
	vrx_compile_stats_t *stats = &list->stats;
	size_t               count = 0;
	for (size_t i = 0; i < r->limits.workers; ++i) {
		count += r->workers[i].count;
		stats->t1_bytes += r->workers[i].bytes;
	}
	if (!s || !reserve(s, count, r->phase_count))
		return false;
	stats->input_draws = count;
	stats->peak_bytes  = stats->t1_bytes + 2ull * count * sizeof(vrx_entry_t) + (r->phase_count + 1) * sizeof(uint32_t);

	/* Empty declarations can still clear or discard attachments. Their
	 * phase spans are empty and require neither reference storage nor ordering. */
	if (!count) {
		memset(s->offsets, 0, (r->phase_count + 1) * sizeof(*s->offsets));
		stats->gather_ns = SDL_GetTicksNS() - start;
		return true;
	}
	vrx_entry_t *out = s->entries;
	for (size_t i = 0; i < r->limits.workers; ++i) {
		const vrx_worker_t *w      = r->workers + i;
		const uint8_t      *cursor = w->arena;
		for (uint32_t j = 0; j < w->count; ++j) {
			const vrx_packet_t *packet = (const vrx_packet_t *)cursor;
			*out++                     = (vrx_entry_t){.packet = packet, .key = packet->sequence};
			cursor += sizeof(*packet) + (packet->tag == VRX_INDEXED ? sizeof(vrx_gcmd_indexed_t) : sizeof(vrx_gcmd_array_t));
		}
	}
	uint64_t gathered = SDL_GetTicksNS();
	partition(s, r->phase_count);
	uint64_t partitioned = SDL_GetTicksNS();
	for (uint32_t i = 0; i < r->phase_count; ++i) {
		uint32_t first = s->offsets[i], n = s->offsets[i + 1] - first;
		if (n && !vrx_order_phase(s->entries + first, s->scratch, n, r->phases[i].order))
			return false;
	}
	stats->gather_ns    = gathered - start;
	stats->partition_ns = partitioned - gathered;
	stats->sort_ns      = SDL_GetTicksNS() - partitioned;
	return true;
}
