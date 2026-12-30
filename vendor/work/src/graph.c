#include "internal.h"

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
	g->arcs[g->arc_count++] = (work_arc){.from = from, .to = to, .reasons = reasons};
	return true;
}

static int compare(const void *x, const void *y)
{
	const work_arc *a = x, *b = y;
	if (a->from != b->from)
		return a->from < b->from ? -1 : 1;
	return (a->to > b->to) - (a->to < b->to);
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

/* Kahn's ready heap uses the rank of the stable name, never arrival order. */
static void push(size_t *heap, size_t i, size_t node)
{
	while (i && heap[(i - 1) / 2] > node) {
		heap[i] = heap[(i - 1) / 2];
		i       = (i - 1) / 2;
	}
	heap[i] = node;
}

static size_t pop(size_t *heap, size_t n)
{
	size_t first = heap[0], last = heap[n], i = 0;
	while (i < n / 2) {
		size_t child = 2 * i + 1;
		if (child + 1 < n && heap[child + 1] < heap[child])
			++child;
		if (heap[child] >= last)
			break;
		heap[i] = heap[child];
		i       = child;
	}
	heap[i] = last;
	return first;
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
		work_node *from = g->nodes + a->from, *to = g->nodes + a->to;
		a->outgoing    = from->outgoing;
		a->incoming    = to->incoming;
		from->outgoing = to->incoming = k;
		++to->pending;
	}
	size_t ready = 0, used = 0;
	for (size_t i = 0; i < g->count; ++i)
		if ((!live_only || g->nodes[i].live) && !g->nodes[i].pending)
			push(g->queue, ready++, i);
	while (ready) {
		size_t i         = pop(g->queue, --ready);
		g->order[used++] = i;
		for (size_t k = g->nodes[i].outgoing; k; k = g->arcs[k - 1].outgoing) {
			size_t next = g->arcs[k - 1].to;
			if (!--g->nodes[next].pending)
				push(g->queue, ready++, next);
		}
	}
	return used == (live_only ? g->live_count : g->count);
}

/* A blocked node may be downstream. Follow the smallest unresolved
 * predecessor until the walk closes, then report that actual edge. */
static bool cycle(work_build *g)
{
	size_t i = 0;
	while (!g->nodes[i].pending)
		++i;
	work_arc a;
	do {
		g->nodes[i].seen = true;
		size_t k         = g->nodes[i].incoming;
		while (!g->nodes[g->arcs[k - 1].from].pending)
			k = g->arcs[k - 1].incoming;
		a = g->arcs[k - 1];
		i = a.from;
	} while (!g->nodes[i].seen);
	g->error = (work_diagnostic){WORK_CYCLE, "dependency cycle", name(g, i), name(g, a.to), a.reasons};
	return false;
}

/* The incoming links still describe the full graph. Stop at the first
 * live predecessor along each explicit path. A data bit alone cannot cross. */
static bool bridge(work_build *g, size_t target)
{
	size_t n    = 1;
	g->queue[0] = target;
	for (size_t i = 0; i < n; ++i) {
		for (size_t k = g->nodes[g->queue[i]].incoming; k; k = g->arcs[k - 1].incoming) {
			work_arc a = g->arcs[k - 1];
			if (!(a.reasons & WORK_ORDER))
				continue;
			work_node *v = g->nodes + a.from;
			if (v->live) {
				if (i && !work_link(g, a.from, target, WORK_ORDER))
					return false;
			} else if (!v->seen) {
				v->seen       = true;
				g->queue[n++] = a.from;
			}
		}
	}
	for (size_t i = 1; i < n; ++i)
		g->nodes[g->queue[i]].seen = false;
	return true;
}

bool work_project(work_build *g)
{
	combine(g);
	if (!work_schedule(g, false))
		return cycle(g);
	for (size_t i = g->count; i; --i) {
		size_t node = g->order[i - 1];
		if (!g->nodes[node].live)
			continue;
		++g->live_count;
		for (size_t k = g->nodes[node].incoming; k; k = g->arcs[k - 1].incoming) {
			work_arc a = g->arcs[k - 1];
			if (a.reasons & WORK_DATA)
				g->nodes[a.from].live = true;
		}
	}
	for (size_t i = 0; i < g->count; ++i)
		if (g->nodes[i].live && !bridge(g, i))
			return false;
	size_t live = 0;
	for (size_t i = 0; i < g->arc_count; ++i) {
		work_arc a = g->arcs[i];
		if (g->nodes[a.from].live && g->nodes[a.to].live)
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
		p->dependencies[i] = (work_dependency){{name(g, a.from), name(g, a.to)}, a.reasons};
	}
	return true;
}
