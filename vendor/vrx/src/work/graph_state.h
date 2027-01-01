#ifndef WORK_GRAPH_STATE_H
#define WORK_GRAPH_STATE_H

/* Define work_index for dense node indices and counts. Keep payloads
 * outside the graph. Links are one-based size_t arc indices, zero ends
 * a list. Only indices survive an append. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	size_t incoming, outgoing, pending;
	bool   live, seen;
} work_node;

typedef struct {
	work_index before, after;
	unsigned   reasons;
	size_t     incoming, outgoing;
} work_arc;

typedef struct {
	work_node  *nodes;
	work_index  count, live_count;
	work_arc   *arcs;
	size_t      arc_count, arc_capacity;
	work_index *order, *queue;
	/* Multiple projections keep the validated full order and arc prefix. */
	work_index *full_order;
	size_t      structural;
} work_graph;

/* Domain identifiers, independent of node indices. A branch supplies
 * two permitted constraints, a retry just one. Only the driver saves
 * graph prefixes and decides when to use a remaining alternative. */
typedef struct {
	size_t before, after;
} work_constraint;

typedef enum {
	WORK_ACCEPT,
	WORK_REJECT,
	WORK_RETRY,
	WORK_BRANCH
} work_verdict;

/* Start with zeroed storage. Release even a partially initialized graph. */
static inline bool work_graph_init(work_graph *g, work_index n, bool multiple)
{
	g->nodes = calloc(n, sizeof(*g->nodes));
	g->queue = calloc(n, sizeof(*g->queue));
	g->order = calloc(n, sizeof(*g->order));
	if (multiple)
		g->full_order = calloc(n, sizeof(*g->full_order));
	if (n && (!g->nodes || !g->queue || !g->order || (multiple && !g->full_order)))
		return false;
	g->count = n;
	return true;
}

static inline void work_graph_release(work_graph *g)
{
	free(g->full_order);
	free(g->order);
	free(g->queue);
	free(g->nodes);
	free(g->arcs);
}

/* Grow a full array. Commit capacity only after the allocation succeeds. */
static inline void *work_grow(void *array, size_t *capacity, size_t width, size_t initial)
{
	size_t limit = SIZE_MAX / width;
	if (*capacity > limit / 2 || initial > limit)
		return NULL;
	size_t next   = *capacity ? *capacity * 2 : initial;
	void  *result = realloc(array, next * width);
	if (result)
		*capacity = next;
	return result;
}

static inline void work_graph_attach(work_graph *g, size_t link)
{
	work_arc  *a    = g->arcs + link - 1;
	work_node *from = g->nodes + a->before, *to = g->nodes + a->after;
	a->incoming  = to->incoming;
	a->outgoing  = from->outgoing;
	to->incoming = from->outgoing = link;
}

static inline bool work_graph_link(work_graph *g, work_index before, work_index after, unsigned reasons)
{
	assert(before < g->count && after < g->count);
	if (g->arc_count == g->arc_capacity) {
		work_arc *next = work_grow(g->arcs, &g->arc_capacity, sizeof(*next), 16);
		if (!next)
			return false;
		g->arcs = next;
	}
	g->arcs[g->arc_count] = (work_arc){.before = before, .after = after, .reasons = reasons};
	work_graph_attach(g, ++g->arc_count);
	return true;
}

/* Pair reduction invalidates all prior checkpoints and links. Attach
 * backwards so the first sorted predecessor wins the cycle walk. */
static inline void work_graph_reindex(work_graph *g, size_t count)
{
	for (work_index i = 0; i < g->count; ++i)
		g->nodes[i].incoming = g->nodes[i].outgoing = 0;
	g->arc_count = count;
	for (size_t k = count; k; --k)
		work_graph_attach(g, k);
}

/* Only undo appends since the saved prefix. A storage trial retains
 * its live set. The next sort replaces pending counts and order. */
static inline void work_graph_undo(work_graph *g, size_t prefix)
{
	assert(prefix <= g->arc_count);
	while (g->arc_count > prefix) {
		work_arc a                  = g->arcs[--g->arc_count];
		g->nodes[a.before].outgoing = a.outgoing;
		g->nodes[a.after].incoming  = a.incoming;
	}
}

static inline void work_graph_save(work_graph *g)
{
	g->structural = g->arc_count;
	if (g->count)
		memcpy(g->full_order, g->order, g->count * sizeof(*g->order));
}

static inline void work_graph_restore(work_graph *g)
{
	work_graph_undo(g, g->structural);
	if (g->count)
		memcpy(g->order, g->full_order, g->count * sizeof(*g->order));
	g->live_count = 0;
	for (work_index i = 0; i < g->count; ++i)
		g->nodes[i].live = false;
}

static inline void work_graph_seed(work_graph *g, work_index node)
{
	assert(node < g->count);
	g->nodes[node].live = true;
}

static inline bool work_graph_active(const work_graph *g, work_arc a)
{
	return g->nodes[a.before].live && g->nodes[a.after].live;
}

#endif
