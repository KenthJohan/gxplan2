#include "internal.h"
#include "../resources/versions.h"
#include <stdlib.h>

/* A writer owns a disjoint region. Coverage has already forwarded exactly
 * the inherited gaps to the versions that supplied them. Sweep the uses
 * of each writer (or entry) by byte, or by layer in one mip/aspect band.
 * The latest active reader determines the last use at each coordinate. */
typedef struct {
	uint32_t start, end, last;
} span_t;

typedef struct {
	span_t         *spans;
	size_t          used, capacity;
	vrx_lifetime_t *items;
	size_t          count, reserved;
} sweep_t;

static bool exhausted(void)
{
	return vrx_logical_fail("lifetime allocation failed", NULL, 0, NULL, 0);
}

static bool append(sweep_t *s, uint32_t start, uint32_t length, uint32_t last)
{
	if (s->used == s->capacity) {
		size_t n = s->capacity ? 2 * s->capacity : 16;
		if (n > SIZE_MAX / sizeof(*s->spans))
			return exhausted();
		span_t *p = realloc(s->spans, n * sizeof(*p));
		if (!p)
			return exhausted();
		s->spans    = p;
		s->capacity = n;
	}
	s->spans[s->used++] = (span_t){start, start + length, last};
	return true;
}

static int compare(const void *a, const void *b)
{
	uint32_t x = ((const span_t *)a)->start, y = ((const span_t *)b)->start;
	return (x > y) - (x < y);
}

static bool emit(sweep_t *s, vrx_lifetime_t value)
{
	if (s->count == s->reserved) {
		size_t n = s->reserved ? 2 * s->reserved : 8;
		if (n > SIZE_MAX / sizeof(*s->items))
			return exhausted();
		vrx_lifetime_t *p = realloc(s->items, n * sizeof(*p));
		if (!p)
			return exhausted();
		s->items    = p;
		s->reserved = n;
	}
	s->items[s->count++] = value;
	return true;
}

/* Reuse the consumed prefix of the sorted spans as a max-heap. Expired
 * readers below its head cannot affect the current interval. */
static bool sweep(sweep_t *s, vrx_lifetime_t value)
{
	if (!s->used)
		return true;
	span_t *p = s->spans;
	qsort(p, s->used, sizeof(*p), compare);
	size_t   ready = 0, next = 0, base = s->count;
	uint32_t pos = p[0].start;
	while (ready || next < s->used) {
		while (next < s->used && p[next].start == pos) {
			span_t add = p[next++];
			size_t i   = ready++;
			while (i && p[(i - 1) / 2].last < add.last) {
				p[i] = p[(i - 1) / 2];
				i    = (i - 1) / 2;
			}
			p[i] = add;
		}
		while (ready && p[0].end <= pos) {
			span_t tail = p[--ready];
			size_t i    = 0;
			while (2 * i + 1 < ready) {
				size_t j = 2 * i + 1;
				if (j + 1 < ready && p[j + 1].last > p[j].last)
					++j;
				if (p[j].last <= tail.last)
					break;
				p[i] = p[j];
				i    = j;
			}
			p[i] = tail;
		}
		uint32_t end = next < s->used ? p[next].start : UINT32_MAX;
		if (ready) {
			if (p[0].end < end)
				end = p[0].end;
			value.last = p[0].last;
			if (value.range.kind == VRX_BUFFER_RANGE) {
				value.range.buffer.byte_offset = pos;
				value.range.buffer.byte_size   = end - pos;
			} else {
				value.range.texture.first_layer = pos;
				value.range.texture.layer_count = end - pos;
			}
			vrx_lifetime_t *previous = s->count > base ? &s->items[s->count - 1] : NULL;
			if (previous && previous->last == value.last && value.range.kind == VRX_BUFFER_RANGE &&
			    previous->range.buffer.byte_offset + previous->range.buffer.byte_size == pos)
				previous->range.buffer.byte_size += end - pos;
			else if (!emit(s, value))
				return false;
		}
		pos = end;
	}
	return true;
}

static bool source(sweep_t *s, const vrx_analysis_t *g, const vrx_result_t *v,
vrx_region_t range, uint32_t first, uint32_t exit_step)
{
	bool     image = range.kind == VRX_TEXTURE_RANGE;
	uint32_t mip   = image ? range.texture.first_mip : 0;
	uint32_t limit = image ? mip + range.texture.mip_count : 1;
	while (mip < limit) {
		uint32_t end = limit;
		s->used      = 0;
		if (first && !append(s, image ? range.texture.first_layer : range.buffer.byte_offset,
		             image ? range.texture.layer_count : range.buffer.byte_size, first))
			return false;
		const vrx_use_t *lists[] = {v->readers, v->roots};
		for (unsigned k = 0; k < 2; ++k) {
			for (const vrx_use_t *r = lists[k]; r; r = r->next) {
				if (k ? r->choice != g->choice : !g->nodes[r->node].live)
					continue;
				uint32_t     last = k ? exit_step : g->queue[r->node];
				vrx_region_t x    = vrx_region_intersection(range, r->access->range);
				if (x.kind == VRX_TEXTURE_RANGE) {
					vrx_texture_view_t t    = x.texture;
					uint32_t           stop = t.first_mip + t.mip_count;
					if (stop <= mip)
						continue;
					if (t.first_mip > mip) {
						if (t.first_mip < end)
							end = t.first_mip;
						continue;
					}
					if (stop < end)
						end = stop;
					if (!append(s, t.first_layer, t.layer_count, last))
						return false;
				} else if (x.kind == VRX_BUFFER_RANGE && !append(s, x.buffer.byte_offset, x.buffer.byte_size, last))
					return false;
			}
		}
		vrx_lifetime_t value = {.version = v->version->id, .range = range, .first = first};
		if (image) {
			value.range.texture.first_mip = mip;
			value.range.texture.mip_count = end - mip;
		}
		if (!sweep(s, value))
			return false;
		mip = end;
	}
	return true;
}

static bool intervals(sweep_t *s, const vrx_analysis_t *g, const vrx_result_t *v,
vrx_region_t range, uint32_t first, uint32_t exit_step)
{
	if (range.kind == VRX_BUFFER_RANGE)
		return source(s, g, v, range, first, exit_step);
	for (uint32_t aspects = range.texture.aspects; aspects; aspects &= aspects - 1) {
		range.texture.aspects = aspects & -aspects;
		if (!source(s, g, v, range, first, exit_step))
			return false;
	}
	return true;
}

bool vrx_graph_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph)
{
	/* The ready queue is idle until the next root choice. */
	for (uint32_t i = 0; i < graph->live_count; ++i)
		g->queue[g->order[i]] = i + 1;
	sweep_t s  = {0};
	bool    ok = true;
	for (uint32_t i = 0; ok && i < g->logical->desc->version_count; ++i) {
		const vrx_result_t *v = g->results + i;
		if (v->version->origin != VRX_PRODUCED)
			ok = intervals(&s, g, v, v->version->extent, 0, graph->live_count + 1);
		for (const vrx_use_t *w = v->writers; ok && w; w = w->next)
			if (g->nodes[w->node].live)
				ok = intervals(&s, g, v, w->access->range, g->queue[w->node], graph->live_count + 1);
	}
	free(s.spans);
	graph->lifetimes      = s.items;
	graph->lifetime_count = s.count;
	return ok;
}
