#include "internal.h"

/* Stable name rank is the index in the sorted operation table. */
typedef work_build work_graph;
typedef size_t     work_index;

static inline work_index work_graph_key(const work_graph *g, work_index i)
{
	(void)g;
	return i;
}

#include "work/graph.h"

size_t work_find(const work_build *g, work_id id)
{
	size_t lo = 0, hi = g->count;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		if (name(g, mid) == id)
			return mid;
		if (name(g, mid) < id)
			lo = mid + 1;
		else
			hi = mid;
	}
	return SIZE_MAX;
}

bool work_link(work_build *g, size_t from, size_t to, unsigned reasons)
{
	if (g->arc_count == g->arc_capacity) {
		work_arc *next = work_grow(g->arcs, &g->arc_capacity, sizeof(*next));
		if (!next)
			return exhausted(g);
		g->arcs = next;
	}
	g->arcs[g->arc_count++] = (work_arc){.before = from, .after = to, .reasons = reasons};
	return true;
}

static int compare(const void *x, const void *y)
{
	const work_arc *a = x, *b = y;
	if (a->before != b->before)
		return a->before < b->before ? -1 : 1;
	return (a->after > b->after) - (a->after < b->after);
}

/* Merge reasons independently of the records that induced each edge. */
static void combine(work_build *g)
{
	if (!g->arc_count)
		return;
	qsort(g->arcs, g->arc_count, sizeof(*g->arcs), compare);
	size_t n = 1;
	for (size_t i = 1; i < g->arc_count; ++i) {
		if (!compare(g->arcs + n - 1, g->arcs + i))
			g->arcs[n - 1].reasons |= g->arcs[i].reasons;
		else
			g->arcs[n++] = g->arcs[i];
	}
	g->arc_count = n;
}

/* Rebuild adjacency from the active prefix. A storage decision can append
 * constraints and undo the entire decision by restoring the prefix length. */
bool work_schedule(work_build *g, bool live_only)
{
	for (size_t i = 0; i < g->count; ++i) {
		work_node *v = g->nodes + i;
		v->incoming = v->outgoing = v->pending = 0;
	}
	for (size_t k = g->arc_count; k; --k) {
		work_arc  *a    = g->arcs + k - 1;
		work_node *from = g->nodes + a->before, *to = g->nodes + a->after;
		a->outgoing    = from->outgoing;
		a->incoming    = to->incoming;
		from->outgoing = to->incoming = k;
		++to->pending;
	}
	size_t count;
	return work_graph_order(g, g->count, live_only, &count);
}

bool work_project(work_build *g)
{
	combine(g);
	if (!work_schedule(g, false)) {
		const work_arc *a = work_graph_cycle(g);
		g->error          = (work_diagnostic){WORK_CYCLE, "dependency cycle", name(g, a->before), name(g, a->after), a->reasons};
		return false;
	}
	g->live_count = work_graph_live(g, g->count, WORK_DATA);
	if (!work_graph_bridge(g, g->count, WORK_ORDER, work_link))
		return false;
	size_t live = 0;
	for (size_t i = 0; i < g->arc_count; ++i) {
		work_arc a = g->arcs[i];
		if (g->nodes[a.before].live && g->nodes[a.after].live)
			g->arcs[live++] = a;
	}
	g->arc_count = live;
	combine(g);
	work_plan *p    = &g->plan;
	p->dependencies = calloc(g->arc_count, sizeof(*p->dependencies));
	if (g->arc_count && !p->dependencies)
		return exhausted(g);
	p->dependency_count = g->arc_count;
	for (size_t i = 0; i < g->arc_count; ++i) {
		work_arc a         = g->arcs[i];
		p->dependencies[i] = (work_dependency){{name(g, a.before), name(g, a.after)}, a.reasons};
	}
	return true;
}
