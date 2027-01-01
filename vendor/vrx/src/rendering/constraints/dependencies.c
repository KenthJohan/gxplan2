#include "internal.h"
#include "../resources/versions.h"
#include "../../core/array.h"
#include <stdlib.h>

#ifdef VRX_BENCH_DEPENDENCIES
#include <time.h>
extern uint64_t vrx_graph_ns[3];
static uint64_t now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
#define START_TIMER uint64_t start_ns = now()
#define SAMPLE_TIMER(i)                       \
	do {                                      \
		uint64_t end_ns = now();              \
		vrx_graph_ns[i] += end_ns - start_ns; \
		start_ns = end_ns;                    \
	} while (0)
#else
#define START_TIMER     ((void)0)
#define SAMPLE_TIMER(i) ((void)0)
#endif

static bool sequence(vrx_analysis_t *g)
{
	const vrx_logical_desc_t *d = g->logical->desc;
	for (uint32_t i = 0; i < d->edge_count; ++i) {
		vrx_edge_t e = d->edges[i];
		if (!work_graph_link(&g->graph, vrx_work_index(g->logical, e.before), vrx_work_index(g->logical, e.after), VRX_DEP_ORDER))
			return vrx_report_graph_exhaustion(g);
	}
	for (uint32_t i = 0; i < d->pass_count; ++i) {
		const vrx_logical_pass_t *p        = d->passes + i;
		uint32_t                  previous = UINT32_MAX;
		for (uint32_t j = 0; j < p->phase_count; ++j) {
			const vrx_logical_phase_t *phase = p->phases + j;
			for (uint32_t k = 0; k < phase->group_count; ++k) {
				uint32_t id = vrx_work_index(g->logical, phase->groups[k]);
				if (previous != UINT32_MAX && !work_graph_link(&g->graph, previous, id, VRX_DEP_ORDER))
					return vrx_report_graph_exhaustion(g);
				previous = id;
			}
		}
	}
	return true;
}

/* Only terminal uses and the inherited fragments of partial buffer reads
 * need their own range. Ordinary uses borrow the expanded declarations. */
typedef struct fragment {
	vrx_access_t     access;
	vrx_use_t        use;
	struct fragment *next;
} fragment_t;

static bool select_range(fragment_t **pool, vrx_result_t *v, vrx_region_t range, const vrx_use_t *source)
{
	fragment_t *item = malloc(sizeof(*item));
	if (!item)
		return vrx_logical_fail("range allocation failed", NULL, v->version->id, NULL, 0);
	item->next           = *pool;
	*pool                = item;
	item->access         = source->access ? *source->access : (vrx_access_t){0};
	item->access.version = v->version->id;
	item->access.range   = range;
	vrx_use_t **list     = source->node == UINT32_MAX ? &v->roots : &v->readers;
	item->use            = (vrx_use_t){&item->access, source->node, source->choice, *list};
	*list                = &item->use;
	return true;
}

static bool terminal(const vrx_analysis_t *g, const vrx_result_t *v, vrx_region_t overlap)
{
	for (const vrx_use_t *r = v->roots; r; r = r->next)
		if (r->choice == g->choice && vrx_region_intersection(r->access->range, overlap).kind)
			return true;
	return false;
}

static const vrx_work_t *owner(const vrx_analysis_t *g, const vrx_use_t *use)
{
	return use ? g->logical->groups[use->node].work : NULL;
}

/* Stable merge of the writer list. Halving bounds the stack by the
 * number of bits in the access count, independent of graph depth. */
static vrx_use_t *order_updates(vrx_use_t *items)
{
	if (!items || !items->next)
		return items;
	vrx_use_t *mid = items;
	for (vrx_use_t *end = items->next; end && end->next; end = end->next->next)
		mid = mid->next;
	vrx_use_t *b = mid->next;
	mid->next    = NULL;
	vrx_use_t *a = order_updates(items);
	b            = order_updates(b);
	vrx_use_t *head, **tail = &head;
	while (a && b) {
		vrx_use_t **next = a->access->range.buffer.byte_offset <= b->access->range.buffer.byte_offset ? &a : &b;
		*tail            = *next;
		*next            = (*next)->next;
		tail             = &(*tail)->next;
	}
	*tail = a ? a : b;
	return head;
}

static bool index_uses(vrx_analysis_t *g, vrx_result_t *results, vrx_use_t *items, vrx_choices_t choices)
{
	const vrx_logical_desc_t *d = g->logical->desc;
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = &d->versions[i];
		if (v->write.ring && !vrx_upload_version_current(v))
			return vrx_logical_fail("expired frame write", NULL, v->id, NULL, 0);
		results[i].version = v;
		if (v->previous) {
			vrx_result_t *old = results + vrx_version_index(g->logical, v->previous);
			old->only_child   = ++old->children == 1 ? v->id : 0;
		}
	}
	for (uint32_t c = 0; c < choices.count; ++c) {
		const vrx_root_set_t *set  = choices.sets + c;
		vrx_use_t             root = {.node = UINT32_MAX, .choice = c};
		for (uint32_t i = 0; i < set->count; ++i) {
			vrx_result_t *v = results + vrx_version_index(g->logical, set->roots[i].version);
			if ((!v->roots || v->roots->choice != c) && !select_range(&g->fragments, v, v->version->extent, &root))
				return false;
		}
	}
	for (uint32_t i = 0; i < d->work_count; ++i) {
		const vrx_work_group_t *group = &g->logical->groups[i];
		for (size_t j = 0; j < group->access_count; ++j) {
			const vrx_access_t *a    = &group->accesses[j];
			vrx_result_t       *v    = &results[vrx_version_index(g->logical, a->version)];
			bool                read = a->intent == VRX_READ || a->intent == VRX_READ_PREFIX;
			vrx_use_t         **head = read ? &v->readers : &v->writers;
			if (read && a->role == VRX_ACCESS_ATTACHMENT && a->range.texture.aspects == VRX_ASPECT_COLOR &&
			    v->version->origin != VRX_PRODUCED)
				return vrx_logical_fail("imported color load", group->work, a->version, NULL, 0);
			*items = (vrx_use_t){a, i, 0, *head};
			*head  = items++;
		}
	}
	for (uint32_t i = 0; i < d->version_count; ++i) {
		vrx_result_t *v = results + i;
		v->direct       = v->readers;
		if (v->version->previous)
			v->writers = order_updates(v->writers);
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

static bool inherit(fragment_t **pool, vrx_result_t *old, const vrx_use_t *reader, uint32_t first, uint32_t end)
{
	vrx_region_t gap       = old->version->extent;
	gap.buffer.byte_offset = first;
	gap.buffer.byte_size   = end - first;
	return select_range(pool, old, gap, reader);
}

static bool cover(vrx_analysis_t *g, const vrx_result_t *v, const vrx_use_t *use, vrx_result_t *old, fragment_t **pool)
{
	const vrx_use_t *reader  = use->node == UINT32_MAX ? NULL : use;
	vrx_region_t     range   = use->access->range;
	area_t           missing = area(range);
	uint32_t         cursor  = old ? range.buffer.byte_offset : 0;
	for (const vrx_use_t *w = v->writers; w; w = w->next) {
		const vrx_access_t *a = w->access;
		if (a->intent == VRX_MAY_WRITE ||
		    (a->intent == VRX_WRITE_PREFIX && (!reader || reader->access->intent != VRX_READ_PREFIX)))
			continue;
		vrx_region_t overlap = vrx_region_intersection(range, a->range);
		if (!overlap.kind)
			continue;
		if (old) {
			uint32_t first = overlap.buffer.byte_offset;
			if (first > cursor && !inherit(pool, old, use, cursor, first))
				return false;
			cursor = first + overlap.buffer.byte_size;
		}
		area_t supplied = area(overlap);
		missing.main -= supplied.main;
		missing.stencil -= supplied.stencil;
		if (reader && !work_graph_link(&g->graph, w->node, reader->node, VRX_DEP_RAW))
			return vrx_report_graph_exhaustion(g);
	}
	if (old) {
		uint32_t end = range.buffer.byte_offset + range.buffer.byte_size;
		return cursor == end || inherit(pool, old, use, cursor, end);
	}
	if (missing.main || missing.stencil)
		return vrx_logical_fail(reader ? "missing producer for read" : "missing producer for root",
		owner(g, reader), v->version->id, owner(g, v->writers), 0);
	return true;
}

static bool data_flow(vrx_analysis_t *g, const vrx_result_t *v, vrx_result_t *old, fragment_t **pool)
{
	if (v->version->origin != VRX_PRODUCED)
		return true;
	if (old && !v->writers)
		return vrx_logical_fail("partial update without writes", NULL, v->version->id, NULL, 0);
	for (const vrx_use_t *a = v->writers; a; a = a->next)
		for (const vrx_use_t *b = a->next; b; b = old ? NULL : b->next)
			if (vrx_region_intersection(a->access->range, b->access->range).kind)
				return vrx_logical_fail("ambiguous writes", owner(g, a), v->version->id, owner(g, b), 0);
	for (const vrx_use_t *r = v->readers; r; r = r->next)
		if (!cover(g, v, r, old, pool))
			return false;
	for (const vrx_use_t *r = v->roots; r; r = r->next)
		if (!cover(g, v, r, old, pool))
			return false;
	return true;
}

/* Process descendants first. The last child visits its parent, with all
 * preserved reads now attributed to that parent. No recursion on user data. */
static bool coverage(vrx_analysis_t *g, vrx_result_t *results, fragment_t **pool)
{
	uint32_t n = g->logical->desc->version_count, visited = 0;
	for (uint32_t i = 0; i < n; ++i) {
		vrx_result_t *v = results + i;
		if (v->children)
			continue;
		for (;;) {
			vrx_version_id_t previous = v->version->previous;
			vrx_result_t    *old      = previous ? results + vrx_version_index(g->logical, previous) : NULL;
			if (!data_flow(g, v, old, pool))
				return false;
			++visited;
			if (!old || --old->children)
				break;
			v           = old;
			v->children = UINT32_MAX; /* Already visited through its last child. */
		}
	}
	if (visited != n)
		for (uint32_t i = 0; i < n; ++i)
			if (results[i].children && results[i].children != UINT32_MAX)
				return vrx_logical_fail("partial update cycle", NULL, results[i].version->id, NULL, results[i].version->previous);
	return true;
}

/* Reuse is a constraint on surviving work only. Readers of bytes outside
 * the particular intersection can still run after the replacement. */
static bool protect(vrx_analysis_t *g, const vrx_result_t *old, const vrx_use_t *writer, vrx_region_t overlap)
{
	/* Every inherited fragment of a sole child excludes that child's
	 * guaranteed writes. Siblings, conditional writes and direct reads
	 * still need the general overlap test. */
	bool excludes = old->only_child == writer->access->version && writer->access->intent == VRX_WRITE;
	for (const vrx_use_t *r = excludes ? old->direct : old->readers; r; r = r->next) {
		if (g->graph.nodes[r->node].live && r->node != writer->node &&
		    vrx_region_intersection(r->access->range, overlap).kind &&
		    !work_graph_link(&g->graph, r->node, writer->node, VRX_DEP_WAR))
			return vrx_report_graph_exhaustion(g);
	}
	return true;
}

typedef struct {
	const vrx_result_t *result;
	const vrx_use_t    *writer;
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
	if (a.writer->node == b.writer->node || (terminal(g, a.result, overlap) && terminal(g, b.result, overlap)))
		return vrx_logical_fail("ambiguous writes to shared storage", owner(g, a.writer), a.result->version->id,
		owner(g, b.writer), b.result->version->id);
	vrx_array_result_t pairs = vrx_array_grow(c->pairs, &c->capacity, c->count, 8, sizeof(*c->pairs));
	if (pairs.error == VRX_ARRAY_OVERFLOW)
		return vrx_logical_fail("too many storage conflicts", NULL, 0, NULL, 0);
	if (pairs.error)
		return vrx_logical_fail("storage analysis allocation failed", NULL, 0, NULL, 0);
	c->pairs             = pairs.data;
	c->pairs[c->count++] = (reuse_t){a, b, overlap};
	return true;
}

static bool shared(vrx_analysis_t *g, conflicts_t *c, const vrx_result_t *a, const vrx_result_t *b)
{
	/* A value already present at entry always precedes a produced value. */
	if (a->version->origin != VRX_PRODUCED) {
		const vrx_result_t *swap = a;
		a                        = b;
		b                        = swap;
	}
	for (const vrx_use_t *x = a->writers; x; x = x->next) {
		if (!g->graph.nodes[x->node].live)
			continue;
		if (b->version->origin != VRX_PRODUCED) {
			vrx_region_t overlap = vrx_region_intersection(x->access->range, b->version->extent);
			if (!overlap.kind)
				continue;
			if (terminal(g, b, overlap))
				return vrx_logical_fail("overwrite of initialized root", owner(g, x), a->version->id, NULL, b->version->id);
			if (!protect(g, b, x, overlap))
				return false;
			continue;
		}
		for (const vrx_use_t *y = b->writers; y; y = y->next) {
			if (!g->graph.nodes[y->node].live)
				continue;
			vrx_region_t overlap = vrx_region_intersection(x->access->range, y->access->range);
			if (overlap.kind && !conflict(g, c, (output_t){a, x}, (output_t){b, y}, overlap))
				return false;
		}
	}
	return true;
}

static bool precedes(const vrx_analysis_t *g, output_t a, output_t b)
{
	const vrx_version_t *v = b.result->version;
	while (v->previous) {
		if (v->previous == a.result->version->id)
			return true;
		v = g->logical->desc->versions + vrx_version_index(g->logical, v->previous);
	}
	return false;
}

/* Terminal ownership, version ancestry and proven paths supply the
 * direction. A reader-before-reuse constraint can resolve another pair. */
static bool resolve(vrx_analysis_t *g, conflicts_t *c)
{
	while (c->count) {
		size_t pending = 0;
		for (size_t i = 0; i < c->count; ++i) {
			reuse_t  p   = c->pairs[i];
			output_t old = p.a, next = p.b;
			bool     ab = precedes(g, p.a, p.b), ba = precedes(g, p.b, p.a);
			bool     last_a = terminal(g, p.a.result, p.overlap), last_b = terminal(g, p.b.result, p.overlap);
			if ((ab && last_a) || (ba && last_b))
				return vrx_logical_fail("overwrite of preserved root", owner(g, p.a.writer), p.a.result->version->id, owner(g, p.b.writer), p.b.result->version->id);
			if (ba || last_a || (!ab && !last_b && work_graph_reaches(&g->graph, p.b.writer->node, p.a.writer->node))) {
				old  = p.b;
				next = p.a;
			} else if (!ab && !last_b && !work_graph_reaches(&g->graph, p.a.writer->node, p.b.writer->node)) {
				c->pairs[pending++] = p;
				continue;
			}
			if (!work_graph_link(&g->graph, old.writer->node, next.writer->node, VRX_DEP_WAW))
				return vrx_report_graph_exhaustion(g);
			if (!protect(g, old.result, next.writer, p.overlap))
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

static int compare_storage_ranges(const void *x, const void *y)
{
	const vrx_version_t *vx = ((const vrx_result_t *)x)->version, *vy = ((const vrx_result_t *)y)->version;
	if (vx->slot != vy->slot)
		return vx->slot < vy->slot ? -1 : 1;
	vrx_region_t a = vx->extent, b = vy->extent;
	if (a.kind != b.kind)
		return a.kind < b.kind ? -1 : 1;
	if (vrx_region_backing(a) != vrx_region_backing(b))
		return vrx_region_backing(a) < vrx_region_backing(b) ? -1 : 1;
	return (start(a) > start(b)) - (start(a) < start(b));
}

/* The logical name index is no longer needed here. Visit only versions
 * of the same allocation whose byte or mip intervals can intersect. */
static bool storage(vrx_analysis_t *g, uint32_t n, conflicts_t *c)
{
	const vrx_result_t *results = g->results;
	for (uint32_t i = 0; i < n; ++i) {
		vrx_region_t a = results[i].version->extent;
		if (!results[i].version->slot && !vrx_region_backing(a))
			continue;
		uint32_t end = start(a) + (a.kind == VRX_BUFFER_RANGE ? a.buffer.byte_size : a.texture.mip_count);
		for (uint32_t j = i + 1; j < n; ++j) {
			vrx_region_t b = results[j].version->extent;
			if (!vrx_same_storage(results[i].version, results[j].version) || start(b) >= end)
				break;
			if (vrx_region_intersection(a, b).kind && !shared(g, c, results + i, results + j))
				return false;
		}
	}
	return resolve(g, c);
}

/* Insert phase and explicit edges first. The cycle walk must see
 * later producer arcs first, even on a pair with both reasons. */
bool vrx_declare_render_dependencies(vrx_analysis_t *g, vrx_choices_t choices)
{
	if (!sequence(g))
		return false;
	const vrx_logical_desc_t *d     = g->logical->desc;
	size_t                    count = 0;
	for (uint32_t i = 0; i < d->work_count; ++i) {
		size_t n = g->logical->groups[i].access_count;
		if (n > SIZE_MAX / sizeof(vrx_use_t) - count)
			return vrx_logical_fail("too many accesses", NULL, 0, NULL, 0);
		count += n;
	}
	g->results = calloc(d->version_count, sizeof(*g->results));
	g->items   = calloc(count, sizeof(*g->items));
	if ((d->version_count && !g->results) || (count && !g->items))
		return vrx_logical_fail("access index allocation failed", NULL, 0, NULL, 0);
	START_TIMER;
	if (!index_uses(g, g->results, g->items, choices))
		return false;
	SAMPLE_TIMER(0);
	if (!coverage(g, g->results, &g->fragments))
		return false;
	SAMPLE_TIMER(1);
	if (d->version_count)
		qsort(g->results, d->version_count, sizeof(*g->results), compare_storage_ranges);
	/* A symbolic slot identifies one allocation even on dead branches.
	 * Physical handles already have separate namespaces by type. */
	for (uint32_t i = 1; i < d->version_count; ++i) {
		const vrx_version_t *a = g->results[i - 1].version, *b = g->results[i].version;
		if (a->slot && a->slot == b->slot && a->extent.kind != b->extent.kind)
			return vrx_logical_fail("incompatible storage slot", NULL, a->id, NULL, b->id);
	}
	return true;
}

/* Terminal fragments were resolved with the reads for all choices. */
bool vrx_seed_render_roots(vrx_analysis_t *g, size_t choice)
{
	g->choice                   = (uint32_t)choice;
	const vrx_logical_desc_t *d = g->logical->desc;
	for (uint32_t i = 0; i < d->work_count; ++i)
		if (g->logical->groups[i].observable)
			work_graph_seed(&g->graph, i);
	for (uint32_t i = 0; i < d->version_count; ++i) {
		vrx_result_t *v = g->results + i;
		if (v->roots)
			for (vrx_use_t *w = v->writers; w; w = w->next)
				if (terminal(g, v, w->access->range))
					work_graph_seed(&g->graph, w->node);
	}
	return true;
}

/* Fixed bindings admit only proven directions on the live projection. */
bool vrx_resolve_storage_hazards(vrx_analysis_t *g, uint32_t version_count)
{
	conflicts_t conflicts = {0};
	START_TIMER;
	bool ok = storage(g, version_count, &conflicts);
	SAMPLE_TIMER(2);
	free(conflicts.pairs);
	return ok;
}

void vrx_graph_free_uses(vrx_analysis_t *g)
{
	while (g->fragments) {
		fragment_t *next = g->fragments->next;
		free(g->fragments);
		g->fragments = next;
	}
	free(g->results);
	free(g->items);
}
