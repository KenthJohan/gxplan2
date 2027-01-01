#ifndef WORK_GRAPH_TRAVERSAL_H
#define WORK_GRAPH_TRAVERSAL_H

/* Include state.h and define work_edge, work_keys and
 * work_graph_key(keys, index). Keys rank ready nodes and identify
 * endpoints when publishing a copy of the active pairs. */

static inline int work_compare_edges(const void *x, const void *y)
{
	const work_edge *a = x, *b = y;
	if (a->before != b->before)
		return a->before < b->before ? -1 : 1;
	return (a->after > b->after) - (a->after < b->after);
}

/* Equal endpoints carry the union of their reasons. Supply only an
 * array whose order and adjacency links are no longer in use. */
static inline size_t work_combine_edges(work_edge *edges, size_t count)
{
	if (count < 2)
		return count;
	qsort(edges, count, sizeof(*edges), work_compare_edges);
	size_t used = 1;
	for (size_t i = 1; i < count; ++i) {
		if (!work_compare_edges(edges + used - 1, edges + i))
			edges[used - 1].reasons |= edges[i].reasons;
		else
			edges[used++] = edges[i];
	}
	return used;
}

/* Materialize an accepted prefix without changing the links needed
 * for subsequent choices. Parallel arcs survive up to this copy. */
static inline bool work_graph_pairs(const work_graph *g, work_keys keys, size_t prefix, work_edge **pairs, size_t *count)
{
	size_t n = 0;
	for (size_t i = 0; i < prefix; ++i)
		n += work_graph_active(g, g->arcs[i]);
	work_edge *edges = calloc(n, sizeof(*edges));
	if (n && !edges)
		return false;
	n = 0;
	for (size_t i = 0; i < prefix; ++i) {
		work_arc a = g->arcs[i];
		if (work_graph_active(g, a))
			edges[n++] = (work_edge){.before = work_graph_key(keys, a.before), .after = work_graph_key(keys, a.after), .reasons = a.reasons};
	}
	size_t used = work_combine_edges(edges, n);
	if (used < n) {
		work_edge *smaller = realloc(edges, used * sizeof(*edges));
		if (!smaller) {
			free(edges);
			return false;
		}
		edges = smaller;
	}
	*pairs = edges;
	*count = used;
	return true;
}

static inline bool work_graph_outgoing(const work_graph *g, work_index node, unsigned reasons)
{
	for (size_t k = g->nodes[node].outgoing; k; k = g->arcs[k - 1].outgoing) {
		work_arc a = g->arcs[k - 1];
		if ((a.reasons & reasons) && g->nodes[a.after].live)
			return true;
	}
	return false;
}

/* At staging only. One-based positions for live nodes remain valid
 * until the next traversal borrows the queue. */
static inline const work_index *work_graph_positions(work_graph *g)
{
	for (work_index i = 0; i < g->live_count; ++i)
		g->queue[g->order[i]] = i + 1;
	return g->queue;
}

static inline void work_ready_push(work_graph *g, work_keys keys, size_t i, work_index node)
{
	while (i) {
		size_t parent = (i - 1) / 2;
		if (work_graph_key(keys, g->queue[parent]) < work_graph_key(keys, node))
			break;
		g->queue[i] = g->queue[parent];
		i           = parent;
	}
	g->queue[i] = node;
}

static inline work_index work_ready_pop(work_graph *g, work_keys keys, size_t remaining)
{
	work_index first = g->queue[0], last = g->queue[remaining];
	size_t     i = 0;
	while (i < remaining / 2) {
		size_t child = 2 * i + 1;
		if (child + 1 < remaining && work_graph_key(keys, g->queue[child + 1]) < work_graph_key(keys, g->queue[child]))
			++child;
		if (work_graph_key(keys, last) < work_graph_key(keys, g->queue[child]))
			break;
		g->queue[i] = g->queue[child];
		i           = child;
	}
	g->queue[i] = last;
	return first;
}

/* Consume one count per selected incoming arc, including parallel arcs.
 * Success leaves every pending count zero. On failure the residual counts
 * identify the blocked subgraph for diagnosis or a storage retry. */
static inline bool work_graph_order(work_graph *g, work_keys keys, bool live_only)
{
	for (work_index i = 0; i < g->count; ++i) {
		g->nodes[i].pending = 0;
		g->nodes[i].seen    = false;
	}
	for (size_t i = 0; i < g->arc_count; ++i) {
		work_arc a = g->arcs[i];
		if (!live_only || work_graph_active(g, a))
			++g->nodes[a.after].pending;
	}
	size_t ready = 0;
	for (work_index i = 0; i < g->count; ++i)
		if ((!live_only || g->nodes[i].live) && !g->nodes[i].pending)
			work_ready_push(g, keys, ready++, i);
	work_index count = 0;
	while (ready) {
		work_index node   = work_ready_pop(g, keys, --ready);
		g->order[count++] = node;
		for (size_t k = g->nodes[node].outgoing; k; k = g->arcs[k - 1].outgoing) {
			work_index next = g->arcs[k - 1].after;
			if ((!live_only || g->nodes[next].live) && !--g->nodes[next].pending)
				work_ready_push(g, keys, ready++, next);
		}
	}
	return count == (live_only ? g->live_count : g->count);
}

static inline void work_graph_visit(work_graph *g, work_index i, size_t *count)
{
	if (!g->nodes[i].seen) {
		g->nodes[i].seen     = true;
		g->queue[(*count)++] = i;
	}
}

static inline void work_graph_clear(work_graph *g, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		g->nodes[g->queue[i]].seen = false;
}

/* Only for a rejected graph. The first blocked node can be downstream
 * of a cycle. Follow unresolved predecessors to an actual repeated node. */
static inline const work_arc *work_graph_cycle(work_graph *g)
{
	work_index i = 0;
	while (!g->nodes[i].pending)
		++i;
	size_t k, count = 0;
	do {
		work_graph_visit(g, i, &count);
		k = g->nodes[i].incoming;
		while (!g->nodes[g->arcs[k - 1].before].pending)
			k = g->arcs[k - 1].incoming;
		i = g->arcs[k - 1].before;
	} while (!g->nodes[i].seen);
	work_graph_clear(g, count);
	return &g->arcs[k - 1];
}

/* Start from this choice's outputs and effects in a validated full order.
 * Only producer bits retain work, even if a pair carries both reasons. */
static inline void work_graph_live(work_graph *g, unsigned data)
{
	work_index n  = g->count;
	g->live_count = 0;
	while (n) {
		work_index node = g->order[--n];
		if (!g->nodes[node].live)
			continue;
		++g->live_count;
		for (size_t k = g->nodes[node].incoming; k; k = g->arcs[k - 1].incoming) {
			work_arc a = g->arcs[k - 1];
			if (a.reasons & data)
				g->nodes[a.before].live = true;
		}
	}
}

/* Only live predecessors can prove a storage direction. */
static inline bool work_graph_reaches(work_graph *g, work_index before, work_index after)
{
	size_t count = 0;
	work_graph_visit(g, after, &count);
	for (size_t i = 0; i < count && !g->nodes[before].seen; ++i) {
		for (size_t k = g->nodes[g->queue[i]].incoming; k; k = g->arcs[k - 1].incoming) {
			work_index from = g->arcs[k - 1].before;
			if (g->nodes[from].live)
				work_graph_visit(g, from, &count);
		}
	}
	bool found = g->nodes[before].seen;
	work_graph_clear(g, count);
	return found;
}

/* Preserve explicit paths to the nearest live predecessors. A direct
 * constraint is already present. link may relocate arcs, so continue by
 * index. A failed append aborts this build. */
static inline bool work_graph_bridge(work_graph *g, unsigned order)
{
	for (work_index after = 0; after < g->count; ++after) {
		if (!g->nodes[after].live)
			continue;
		size_t count = 0;
		work_graph_visit(g, after, &count);
		for (size_t i = 0; i < count; ++i) {
			for (size_t k = g->nodes[g->queue[i]].incoming; k; k = g->arcs[k - 1].incoming) {
				work_arc a = g->arcs[k - 1];
				if (!(a.reasons & order))
					continue;
				if (!g->nodes[a.before].live)
					work_graph_visit(g, a.before, &count);
				else if (i && !work_graph_link(g, a.before, after, order))
					return false;
			}
		}
		work_graph_clear(g, count);
	}
	return true;
}

#endif
