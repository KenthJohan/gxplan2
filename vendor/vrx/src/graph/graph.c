#include "internal.h"
#include <stdlib.h>
#include <string.h>

static bool exhausted(void)
{
	return vrx_logical_fail("graph allocation failed", NULL, 0, NULL, 0);
}

bool vrx_graph_link(vrx_analysis_t *g, uint32_t before, uint32_t after, uint32_t reason)
{
	if (g->count == g->capacity) {
		size_t capacity = g->capacity ? g->capacity * 2 : 16;
		if (capacity > SIZE_MAX / sizeof(*g->arcs))
			return exhausted();
		vrx_arc_t *arcs = realloc(g->arcs, capacity * sizeof(*arcs));
		if (!arcs)
			return exhausted();
		g->arcs     = arcs;
		g->capacity = capacity;
	}
	vrx_node_t *a = &g->nodes[before], *b = &g->nodes[after];
	g->arcs[g->count++] = (vrx_arc_t){before, after, reason, b->incoming, a->outgoing};
	b->incoming = a->outgoing = g->count;
	return true;
}

static bool sequence(vrx_analysis_t *g)
{
	const vrx_logical_desc_t *d = g->logical->desc;
	for (uint32_t i = 0; i < d->edge_count; ++i) {
		vrx_edge_t e = d->edges[i];
		if (!vrx_graph_link(g, vrx_work_index(g->logical, e.before), vrx_work_index(g->logical, e.after), VRX_DEP_ORDER))
			return false;
	}
	for (uint32_t i = 0; i < d->pass_count; ++i) {
		const vrx_logical_pass_t *p        = d->passes + i;
		uint32_t                  previous = UINT32_MAX;
		for (uint32_t j = 0; j < p->phase_count; ++j) {
			const vrx_logical_phase_t *phase = p->phases + j;
			for (uint32_t k = 0; k < phase->group_count; ++k) {
				uint32_t id = vrx_work_index(g->logical, phase->groups[k]);
				if (previous != UINT32_MAX && !vrx_graph_link(g, previous, id, VRX_DEP_ORDER))
					return false;
				previous = id;
			}
		}
	}
	return true;
}

static const vrx_work_t *work(const vrx_analysis_t *g, uint32_t i)
{
	return g->logical->groups[i].work;
}

/* Kahn's ready set is a min-heap keyed solely by the application work ID. */
static void push(vrx_analysis_t *g, size_t i, uint32_t node)
{
	while (i) {
		size_t parent = (i - 1) / 2;
		if (work(g, g->queue[parent])->id < work(g, node)->id)
			break;
		g->queue[i] = g->queue[parent];
		i           = parent;
	}
	g->queue[i] = node;
}

static uint32_t pop(vrx_analysis_t *g, size_t remaining)
{
	uint32_t first = g->queue[0], last = g->queue[remaining];
	size_t   i = 0;
	while (2 * i + 1 < remaining) {
		size_t child = 2 * i + 1;
		if (child + 1 < remaining && work(g, g->queue[child + 1])->id < work(g, g->queue[child])->id)
			++child;
		if (work(g, last)->id < work(g, g->queue[child])->id)
			break;
		g->queue[i] = g->queue[child];
		i           = child;
	}
	g->queue[i] = last;
	return first;
}

/* Follow unsatisfied predecessors to a repeat. A blocked downstream result
 * can have a smaller ID than every actual member of the cycle. */
static bool cycle(vrx_analysis_t *g)
{
	uint32_t i = 0, previous;
	while (!g->nodes[i].pending)
		++i;
	do {
		g->nodes[i].seen = true;
		previous         = i;
		size_t k         = g->nodes[i].incoming;
		while (!g->nodes[g->arcs[k - 1].before].pending)
			k = g->arcs[k - 1].incoming;
		i = g->arcs[k - 1].before;
	} while (!g->nodes[i].seen);
	return vrx_logical_fail("dependency cycle", work(g, i), 0, work(g, previous), 0);
}

static bool order(vrx_analysis_t *g, bool live_only, uint32_t *count)
{
	uint32_t n = g->logical->desc->work_count, expected = 0;
	for (size_t i = 0; i < g->count; ++i) {
		vrx_arc_t a = g->arcs[i];
		if (!live_only || (g->nodes[a.before].live && g->nodes[a.after].live))
			++g->nodes[a.after].pending;
	}
	size_t ready = 0;
	for (uint32_t i = 0; i < n; ++i) {
		if (live_only && !g->nodes[i].live)
			continue;
		++expected;
		if (!g->nodes[i].pending)
			push(g, ready++, i);
	}
	*count = 0;
	while (ready) {
		uint32_t node        = pop(g, --ready);
		g->order[(*count)++] = node;
		for (size_t k = g->nodes[node].outgoing; k; k = g->arcs[k - 1].outgoing) {
			uint32_t next = g->arcs[k - 1].after;
			if ((!live_only || g->nodes[next].live) && !--g->nodes[next].pending)
				push(g, ready++, next);
		}
	}
	return *count == expected || cycle(g);
}

static void visit(vrx_analysis_t *g, uint32_t i, size_t *count)
{
	if (!g->nodes[i].seen) {
		g->nodes[i].seen     = true;
		g->queue[(*count)++] = i;
	}
}

static void clear_visits(vrx_analysis_t *g, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		g->nodes[g->queue[i]].seen = false;
}

bool vrx_graph_reaches(vrx_analysis_t *g, uint32_t before, uint32_t after)
{
	size_t count = 0;
	visit(g, after, &count);
	for (size_t i = 0; i < count && !g->nodes[before].seen; ++i) {
		for (size_t k = g->nodes[g->queue[i]].incoming; k; k = g->arcs[k - 1].incoming) {
			uint32_t from = g->arcs[k - 1].before;
			if (g->nodes[from].live)
				visit(g, from, &count);
		}
	}
	bool found = g->nodes[before].seen;
	clear_visits(g, count);
	return found;
}

/* Preserve A -> dead -> B without executing the dead group or pulling
 * its data inputs into the graph. Stop at each nearest live predecessor. */
static bool bridge(vrx_analysis_t *g, uint32_t after)
{
	size_t count = 0;
	visit(g, after, &count);
	for (size_t i = 0; i < count; ++i) {
		for (size_t k = g->nodes[g->queue[i]].incoming; k; k = g->arcs[k - 1].incoming) {
			vrx_arc_t a = g->arcs[k - 1];
			if (a.reason != VRX_DEP_ORDER)
				continue;
			if (!g->nodes[a.before].live)
				visit(g, a.before, &count);
			else if (i && !vrx_graph_link(g, a.before, after, VRX_DEP_ORDER))
				return false;
		}
	}
	clear_visits(g, count);
	return true;
}

bool vrx_graph_cull(vrx_analysis_t *g)
{
	uint32_t count = g->logical->desc->work_count;
	while (count) {
		uint32_t i = g->order[--count];
		if (!g->nodes[i].live)
			continue;
		for (size_t k = g->nodes[i].incoming; k; k = g->arcs[k - 1].incoming) {
			vrx_arc_t a = g->arcs[k - 1];
			if (a.reason == VRX_DEP_RAW)
				g->nodes[a.before].live = true;
		}
	}
	for (uint32_t i = 0; i < g->logical->desc->work_count; ++i)
		if (g->nodes[i].live && !bridge(g, i))
			return false;
	return true;
}

static int compare(const void *a, const void *b)
{
	const vrx_dependency_t *x = a, *y = b;
	if (x->before != y->before)
		return x->before < y->before ? -1 : 1;
	return (x->after > y->after) - (x->after < y->after);
}

static vrx_graph_t *publish(vrx_analysis_t *g, uint32_t count)
{
	size_t n = 0;
	for (size_t i = 0; i < g->count; ++i) {
		vrx_arc_t a = g->arcs[i];
		if (g->nodes[a.before].live && g->nodes[a.after].live)
			++n;
	}
	vrx_graph_t             *graph    = malloc(sizeof(*graph));
	const vrx_work_group_t **schedule = calloc(count, sizeof(*schedule));
	vrx_dependency_t        *deps     = calloc(n, sizeof(*deps));
	if (!graph || (count && !schedule) || (n && !deps)) {
		free(graph);
		free(schedule);
		free(deps);
		exhausted();
		return NULL;
	}
	for (uint32_t i = 0; i < count; ++i)
		schedule[i] = &g->logical->groups[g->order[i]];
	n = 0;
	for (size_t i = 0; i < g->count; ++i) {
		vrx_arc_t a = g->arcs[i];
		if (g->nodes[a.before].live && g->nodes[a.after].live)
			deps[n++] = (vrx_dependency_t){work(g, a.before)->id, work(g, a.after)->id, a.reason};
	}
	if (n)
		qsort(deps, n, sizeof(*deps), compare);
	size_t used = 0;
	for (size_t i = 0; i < n; ++i) {
		if (used && !compare(&deps[used - 1], &deps[i]))
			deps[used - 1].reasons |= deps[i].reasons;
		else
			deps[used++] = deps[i];
	}
	/* Do not retain duplicate arc capacity for the life of a plan. */
	if (used < n) {
		vrx_dependency_t *pairs = realloc(deps, used * sizeof(*pairs));
		if (!pairs) {
			free(deps);
			free(schedule);
			free(graph);
			exhausted();
			return NULL;
		}
		deps = pairs;
	}
	*graph = (vrx_graph_t){.schedule = schedule, .live_count = count, .dependencies = deps, .dependency_count = used};
	if (!vrx_graph_lifetimes(g, graph)) {
		vrx_graph_free(graph);
		return NULL;
	}
	return graph;
}

/* Order-only paths across dead groups have already been bridged. A
 * surviving outgoing order edge ends the current copy interval. */
static bool order_after(const vrx_analysis_t *g, uint32_t node)
{
	if (work(g, node)->kind != VRX_WORK_COPY)
		return false;
	for (size_t k = g->nodes[node].outgoing; k; k = g->arcs[k - 1].outgoing) {
		vrx_arc_t a = g->arcs[k - 1];
		if ((a.reason & VRX_DEP_ORDER) && g->nodes[a.after].live)
			return true;
	}
	return false;
}

static vrx_execution_t *compact(const vrx_analysis_t *g, uint32_t count)
{
	/* Frame and plan declarations cap the table at 65,536 operations. */
	vrx_execution_t *result = malloc(sizeof(*result) + count * sizeof(*result->steps));
	if (!result) {
		exhausted();
		return NULL;
	}
	result->count = count;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t group   = g->order[i];
		result->steps[i] = (vrx_step_t){group, order_after(g, group)};
	}
	return result;
}

bool vrx_graph_project(const vrx_logical_t *logical, const vrx_root_set_t *choices, uint32_t count,
vrx_graph_t **graphs, vrx_execution_t **executions)
{
	vrx_analysis_t g = {.logical = logical};
	uint32_t       n = logical->desc->work_count, live, done = 0;
	g.nodes        = calloc(n, sizeof(*g.nodes));
	g.queue        = calloc(n, sizeof(*g.queue));
	g.order        = calloc(n, sizeof(*g.order));
	uint32_t *base = count > 1 ? calloc(n, sizeof(*base)) : NULL;
	if (n && (!g.nodes || !g.queue || !g.order || (count > 1 && !base))) {
		exhausted();
		goto finish;
	}
	if (!sequence(&g) || !vrx_graph_dependencies(&g, choices, count) || !order(&g, false, &live))
		goto finish;

	/* Preserve the topological order of the entire graph, even dead
	 * branches. Only arcs appended after this point are choice-specific. */
	size_t structural = g.count;
	if (count > 1 && n)
		memcpy(base, g.order, n * sizeof(*base));
	for (; done < count; ++done) {
		g.choice = done;
		if (done && n) {
			while (g.count > structural) {
				vrx_arc_t a                = g.arcs[--g.count];
				g.nodes[a.before].outgoing = a.outgoing;
				g.nodes[a.after].incoming  = a.incoming;
			}
			memcpy(g.order, base, n * sizeof(*base));
		}
		if (!vrx_graph_select(&g) || !order(&g, true, &live))
			break;
		if (graphs && !(graphs[done] = publish(&g, live)))
			break;
		if (executions && !(executions[done] = compact(&g, live))) {
			if (graphs)
				vrx_graph_free(graphs[done]);
			break;
		}
	}
finish:
	free(base);
	vrx_graph_free_uses(&g);
	free(g.nodes);
	free(g.order);
	free(g.queue);
	free(g.arcs);
	if (done == count)
		return true;
	for (uint32_t i = 0; i < done; ++i) {
		if (graphs)
			vrx_graph_free(graphs[i]);
		if (executions)
			free(executions[i]);
	}
	return false;
}

vrx_graph_t *vrx_graph_build(const vrx_logical_t *logical)
{
	if (!logical) {
		vrx_logical_fail("missing logical declarations", NULL, 0, NULL, 0);
		return NULL;
	}
	vrx_root_set_t choice = {logical->desc->roots, logical->desc->root_count};
	vrx_graph_t   *graph;
	return vrx_graph_project(logical, &choice, 1, &graph, NULL) ? graph : NULL;
}

vrx_execution_t *vrx_execution_build(const vrx_logical_t *logical)
{
	vrx_root_set_t   choice = {logical->desc->roots, logical->desc->root_count};
	vrx_execution_t *execution;
	return vrx_graph_project(logical, &choice, 1, NULL, &execution) ? execution : NULL;
}

void vrx_graph_free(vrx_graph_t *graph)
{
	if (!graph)
		return;
	free((void *)graph->schedule);
	free((void *)graph->dependencies);
	free((void *)graph->lifetimes);
	free(graph);
}
