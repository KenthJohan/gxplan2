#ifndef WORK_GRAPH_H
#define WORK_GRAPH_H

/* Internal C11 specialization. Define work_graph, work_index, work_arc,
 * work_edge and work_graph_key(g, index) before including. Dense indices address nodes,
 * order and queue. Keys are unique. Arc links are one-based, zero ends a
 * list. The owner chooses adjacency order and prepares pending counts.
 * No dynamic dispatch on visits and no second representation of the graph. */
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

static int work_compare_edges(const void *x, const void *y)
{
	const work_edge *a = x, *b = y;
	if (a->before != b->before)
		return a->before < b->before ? -1 : 1;
	return (a->after > b->after) - (a->after < b->after);
}

/* Equal endpoints carry the union of their reasons. Supply only an
 * array whose order and adjacency links are no longer in use. */
static size_t work_combine_edges(work_edge *edges, size_t count)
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

static void work_ready_push(work_graph *g, size_t i, work_index node)
{
	while (i) {
		size_t parent = (i - 1) / 2;
		if (work_graph_key(g, g->queue[parent]) < work_graph_key(g, node))
			break;
		g->queue[i] = g->queue[parent];
		i           = parent;
	}
	g->queue[i] = node;
}

static work_index work_ready_pop(work_graph *g, size_t remaining)
{
	work_index first = g->queue[0], last = g->queue[remaining];
	size_t     i = 0;
	while (i < remaining / 2) {
		size_t child = 2 * i + 1;
		if (child + 1 < remaining && work_graph_key(g, g->queue[child + 1]) < work_graph_key(g, g->queue[child]))
			++child;
		if (work_graph_key(g, last) < work_graph_key(g, g->queue[child]))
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
static bool work_graph_order(work_graph *g, work_index n, bool live_only, work_index *count)
{
	size_t     ready    = 0;
	work_index expected = 0;
	for (work_index i = 0; i < n; ++i) {
		if (live_only && !g->nodes[i].live)
			continue;
		++expected;
		if (!g->nodes[i].pending)
			work_ready_push(g, ready++, i);
	}
	*count = 0;
	while (ready) {
		work_index node      = work_ready_pop(g, --ready);
		g->order[(*count)++] = node;
		for (size_t k = g->nodes[node].outgoing; k; k = g->arcs[k - 1].outgoing) {
			work_index next = g->arcs[k - 1].after;
			if ((!live_only || g->nodes[next].live) && !--g->nodes[next].pending)
				work_ready_push(g, ready++, next);
		}
	}
	return *count == expected;
}

/* Only for a rejected graph. The first blocked node can be downstream
 * of a cycle. Follow unresolved predecessors to an actual repeated node. */
static const work_arc *work_graph_cycle(work_graph *g)
{
	work_index i = 0;
	while (!g->nodes[i].pending)
		++i;
	size_t k;
	do {
		g->nodes[i].seen = true;
		k                = g->nodes[i].incoming;
		while (!g->nodes[g->arcs[k - 1].before].pending)
			k = g->arcs[k - 1].incoming;
		i = g->arcs[k - 1].before;
	} while (!g->nodes[i].seen);
	return &g->arcs[k - 1];
}

/* Start from this choice's outputs and effects in a validated full order.
 * Only producer bits retain work, even if a pair carries both reasons. */
static work_index work_graph_live(work_graph *g, work_index n, unsigned data)
{
	work_index count = 0;
	while (n) {
		work_index node = g->order[--n];
		if (!g->nodes[node].live)
			continue;
		++count;
		for (size_t k = g->nodes[node].incoming; k; k = g->arcs[k - 1].incoming) {
			work_arc a = g->arcs[k - 1];
			if (a.reasons & data)
				g->nodes[a.before].live = true;
		}
	}
	return count;
}

static void work_graph_visit(work_graph *g, work_index i, size_t *count)
{
	if (!g->nodes[i].seen) {
		g->nodes[i].seen     = true;
		g->queue[(*count)++] = i;
	}
}

static void work_graph_clear(work_graph *g, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		g->nodes[g->queue[i]].seen = false;
}

/* Preserve explicit paths to the nearest live predecessors. A direct
 * constraint is already present. link may relocate arcs, so continue by
 * index. A failed append aborts this build. */
static bool work_graph_bridge(work_graph *g, work_index n, unsigned order,
bool (*link)(work_graph *, work_index, work_index, unsigned))
{
	for (work_index after = 0; after < n; ++after) {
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
				else if (i && !link(g, a.before, after, order))
					return false;
			}
		}
		work_graph_clear(g, count);
	}
	return true;
}

#endif
