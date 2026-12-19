#include "internal.h"
#include "../resources/versions.h"
#include <stdlib.h>

typedef struct use {
	const vrx_access_t *access;
	uint32_t            node;
	struct use         *next;
} use_t;

typedef struct {
	const vrx_version_t *version;
	use_t               *readers, *writers;
	bool                 root;
} result_t;

static const vrx_work_t *owner(const vrx_analysis_t *g, const use_t *use)
{
	return use ? g->logical->groups[use->node].work : NULL;
}

static bool index_uses(vrx_analysis_t *g, result_t *results, use_t *items)
{
	const vrx_logical_desc_t *d = g->logical->desc;
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = &d->versions[i];
		if (v->write.ring && !vrx_upload_version_current(v))
			return vrx_logical_fail("expired frame write", NULL, v->id, NULL, 0);
		results[i].version = v;
	}
	for (uint32_t i = 0; i < d->root_count; ++i)
		results[vrx_version_index(g->logical, d->roots[i].version)].root = true;
	for (uint32_t i = 0; i < d->work_count; ++i) {
		const vrx_work_group_t *group = &g->logical->groups[i];
		g->nodes[i].live              = group->observable;
		for (size_t j = 0; j < group->access_count; ++j) {
			const vrx_access_t *a    = &group->accesses[j];
			result_t           *v    = &results[vrx_version_index(g->logical, a->version)];
			bool                read = a->intent == VRX_READ || a->intent == VRX_READ_PREFIX;
			use_t             **head = read ? &v->readers : &v->writers;
			*items                   = (use_t){a, i, *head};
			*head                    = items++;
		}
	}
	return true;
}

/* Producers of a version are disjoint, so the sum of clipped areas proves
 * coverage without enumerating subresources. Count stencil separately so
 * even two full uint32 extents per aspect fit in the two accumulators. */
typedef struct {
	uint64_t main, stencil;
} area_t;

static area_t area(vrx_region_t r)
{
	if (r.kind == VRX_BUFFER_RANGE)
		return (area_t){r.buffer.byte_size, 0};
	uint64_t n = (uint64_t)r.texture.mip_count * r.texture.layer_count;
	return (area_t){r.texture.aspects & (VRX_ASPECT_COLOR | VRX_ASPECT_DEPTH) ? n : 0,
	r.texture.aspects & VRX_ASPECT_STENCIL ? n : 0};
}

static bool cover(vrx_analysis_t *g, const result_t *v, const use_t *reader)
{
	vrx_region_t range   = reader ? reader->access->range : v->version->extent;
	area_t       missing = area(range);
	for (const use_t *w = v->writers; w; w = w->next) {
		const vrx_access_t *a = w->access;
		if (a->intent == VRX_MAY_WRITE ||
		    (a->intent == VRX_WRITE_PREFIX && (!reader || reader->access->intent != VRX_READ_PREFIX)))
			continue;
		vrx_region_t overlap = vrx_region_intersection(range, a->range);
		if (!overlap.kind)
			continue;
		area_t supplied = area(overlap);
		missing.main -= supplied.main;
		missing.stencil -= supplied.stencil;
		if (!reader)
			g->nodes[w->node].live = true;
		else if (!vrx_graph_link(g, w->node, reader->node, VRX_DEP_RAW))
			return false;
	}
	if (missing.main || missing.stencil)
		return vrx_logical_fail(reader ? "missing producer for read" : "missing producer for root",
		owner(g, reader), v->version->id, owner(g, v->writers), 0);
	return true;
}

static bool data_flow(vrx_analysis_t *g, const result_t *v)
{
	if (v->version->origin != VRX_PRODUCED)
		return true;
	for (const use_t *a = v->writers; a; a = a->next)
		for (const use_t *b = a->next; b; b = b->next)
			if (vrx_region_intersection(a->access->range, b->access->range).kind)
				return vrx_logical_fail("ambiguous writes", owner(g, a), v->version->id, owner(g, b), 0);
	for (const use_t *r = v->readers; r; r = r->next)
		if (!cover(g, v, r))
			return false;
	return !v->root || cover(g, v, NULL);
}

/* Reuse is a constraint on surviving work only. Readers of bytes outside
 * the particular intersection can still run after the replacement. */
static bool protect(vrx_analysis_t *g, const result_t *old, const use_t *writer, vrx_region_t overlap)
{
	for (const use_t *r = old->readers; r; r = r->next) {
		if (g->nodes[r->node].live && r->node != writer->node &&
		    vrx_region_intersection(r->access->range, overlap).kind &&
		    !vrx_graph_link(g, r->node, writer->node, VRX_DEP_WAR))
			return false;
	}
	return true;
}

typedef struct {
	const result_t *result;
	const use_t    *writer;
} output_t;

typedef struct {
	output_t     a, b;
	vrx_region_t overlap;
} reuse_t;

typedef struct {
	reuse_t *pairs;
	size_t   count, capacity;
} conflicts_t;

static bool conflict(vrx_analysis_t *g, conflicts_t *c, output_t a, output_t b, vrx_region_t overlap)
{
	if (a.writer->node == b.writer->node || (a.result->root && b.result->root))
		return vrx_logical_fail("ambiguous writes to shared storage", owner(g, a.writer), a.result->version->id,
		owner(g, b.writer), b.result->version->id);
	if (c->count == c->capacity) {
		size_t capacity = c->capacity ? c->capacity * 2 : 8;
		if (capacity > SIZE_MAX / sizeof(*c->pairs))
			return vrx_logical_fail("too many storage conflicts", NULL, 0, NULL, 0);
		reuse_t *pairs = realloc(c->pairs, capacity * sizeof(*pairs));
		if (!pairs)
			return vrx_logical_fail("storage analysis allocation failed", NULL, 0, NULL, 0);
		c->pairs    = pairs;
		c->capacity = capacity;
	}
	c->pairs[c->count++] = (reuse_t){a, b, overlap};
	return true;
}

static bool shared(vrx_analysis_t *g, conflicts_t *c, const result_t *a, const result_t *b)
{
	/* A value already present at entry always precedes a produced value. */
	if (a->version->origin != VRX_PRODUCED) {
		const result_t *swap = a;
		a                    = b;
		b                    = swap;
	}
	for (const use_t *x = a->writers; x; x = x->next) {
		if (!g->nodes[x->node].live)
			continue;
		if (b->version->origin != VRX_PRODUCED) {
			vrx_region_t overlap = vrx_region_intersection(x->access->range, b->version->extent);
			if (!overlap.kind)
				continue;
			if (b->root)
				return vrx_logical_fail("overwrite of initialized root", owner(g, x), a->version->id, NULL, b->version->id);
			if (!protect(g, b, x, overlap))
				return false;
			continue;
		}
		for (const use_t *y = b->writers; y; y = y->next) {
			if (!g->nodes[y->node].live)
				continue;
			vrx_region_t overlap = vrx_region_intersection(x->access->range, y->access->range);
			if (overlap.kind && !conflict(g, c, (output_t){a, x}, (output_t){b, y}, overlap))
				return false;
		}
	}
	return true;
}

/* Terminal ownership and already proven paths are the only sources of
 * direction. A reader-before-reuse constraint can resolve another pair. */
static bool resolve(vrx_analysis_t *g, conflicts_t *c)
{
	while (c->count) {
		size_t pending = 0;
		for (size_t i = 0; i < c->count; ++i) {
			reuse_t  p   = c->pairs[i];
			output_t old = p.a, next = p.b;
			if (p.a.result->root || (!p.b.result->root && vrx_graph_reaches(g, p.b.writer->node, p.a.writer->node))) {
				old  = p.b;
				next = p.a;
			} else if (!p.b.result->root && !vrx_graph_reaches(g, p.a.writer->node, p.b.writer->node)) {
				c->pairs[pending++] = p;
				continue;
			}
			if (!vrx_graph_link(g, old.writer->node, next.writer->node, VRX_DEP_WAW) ||
			    !protect(g, old.result, next.writer, p.overlap))
				return false;
		}
		if (pending == c->count) {
			reuse_t p = c->pairs[0];
			return vrx_logical_fail("ambiguous writes to shared storage", owner(g, p.a.writer), p.a.result->version->id,
			owner(g, p.b.writer), p.b.result->version->id);
		}
		c->count = pending;
	}
	return true;
}

static uint32_t start(vrx_region_t r)
{
	return r.kind == VRX_BUFFER_RANGE ? r.buffer.byte_offset : r.texture.first_mip;
}

static int compare(const void *x, const void *y)
{
	vrx_region_t a = ((const result_t *)x)->version->extent, b = ((const result_t *)y)->version->extent;
	if (a.kind != b.kind)
		return a.kind < b.kind ? -1 : 1;
	if (vrx_region_backing(a) != vrx_region_backing(b))
		return vrx_region_backing(a) < vrx_region_backing(b) ? -1 : 1;
	return (start(a) > start(b)) - (start(a) < start(b));
}

/* The logical name index is no longer needed here. Visit only versions
 * of the same allocation whose byte or mip intervals can intersect. */
static bool storage(vrx_analysis_t *g, result_t *results, conflicts_t *c)
{
	uint32_t n = g->logical->desc->version_count;
	if (n)
		qsort(results, n, sizeof(*results), compare);
	for (uint32_t i = 0; i < n; ++i) {
		vrx_region_t a = results[i].version->extent;
		if (!vrx_region_backing(a))
			continue;
		uint32_t end = start(a) + (a.kind == VRX_BUFFER_RANGE ? a.buffer.byte_size : a.texture.mip_count);
		for (uint32_t j = i + 1; j < n; ++j) {
			vrx_region_t b = results[j].version->extent;
			if (a.kind != b.kind || vrx_region_backing(a) != vrx_region_backing(b) || start(b) >= end)
				break;
			if (vrx_region_intersection(a, b).kind && !shared(g, c, results + i, results + j))
				return false;
		}
	}
	return resolve(g, c);
}

bool vrx_graph_dependencies(vrx_analysis_t *g)
{
	const vrx_logical_desc_t *d     = g->logical->desc;
	size_t                    count = 0;
	for (uint32_t i = 0; i < d->work_count; ++i) {
		size_t n = g->logical->groups[i].access_count;
		if (n > SIZE_MAX / sizeof(use_t) - count)
			return vrx_logical_fail("too many accesses", NULL, 0, NULL, 0);
		count += n;
	}
	result_t   *results   = calloc(d->version_count, sizeof(*results));
	use_t      *items     = calloc(count, sizeof(*items));
	conflicts_t conflicts = {0};
	bool        ok        = false;
	if ((d->version_count && !results) || (count && !items)) {
		vrx_logical_fail("access index allocation failed", NULL, 0, NULL, 0);
		goto done;
	}
	if (!index_uses(g, results, items))
		goto done;
	for (uint32_t i = 0; i < d->version_count; ++i)
		if (!data_flow(g, &results[i]))
			goto done;
	ok = vrx_graph_cull(g) && storage(g, results, &conflicts);
done:
	free(conflicts.pairs);
	free(results);
	free(items);
	return ok;
}
