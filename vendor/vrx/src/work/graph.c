#include "internal.h"

size_t work_find(const work_build *g, work_id id)
{
	size_t lo = 0, hi = g->graph.count;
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

/* Canonical semantic pairs determine portable cycle witnesses. After
 * projection the dense live pairs also form the storage trial prefix. */
static void reduce(work_graph *graph, size_t count)
{
	work_graph_reindex(graph, work_combine_edges(graph->arcs, count));
}

bool work_project(work_build *g)
{
	work_graph *graph = &g->graph;
	reduce(graph, graph->arc_count);
	if (!work_graph_order(graph, g->steps, false)) {
		const work_arc *a = work_graph_cycle(graph);
		g->error          = (work_diagnostic){WORK_CYCLE, "dependency cycle", name(g, a->before), name(g, a->after), a->reasons};
		return false;
	}
	work_graph_live(graph, WORK_DATA);
	if (!work_graph_bridge(graph, WORK_ORDER))
		return exhausted(g);
	size_t live = 0;
	for (size_t i = 0; i < graph->arc_count; ++i) {
		work_arc a = graph->arcs[i];
		if (work_graph_active(graph, a))
			graph->arcs[live++] = a;
	}
	reduce(graph, live);
	work_plan *p    = &g->plan;
	p->dependencies = calloc(graph->arc_count, sizeof(*p->dependencies));
	if (graph->arc_count && !p->dependencies)
		return exhausted(g);
	p->dependency_count = graph->arc_count;
	for (size_t i = 0; i < graph->arc_count; ++i) {
		work_arc a         = graph->arcs[i];
		p->dependencies[i] = (work_dependency){{name(g, a.before), name(g, a.after)}, a.reasons};
	}
	return true;
}
