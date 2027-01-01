#include "internal.h"

static bool sequence(vrx_analysis_t *g)
{
	const vrx_logical_desc_t *d = g->logical->desc;
	for (uint32_t i = 0; i < d->edge_count; ++i) {
		vrx_edge_t e = d->edges[i];
		if (!work_graph_link(&g->graph, vrx_work_index(g->logical, e.before), vrx_work_index(g->logical, e.after), VRX_DEP_ORDER))
			return vrx_graph_exhausted();
	}
	for (uint32_t i = 0; i < d->pass_count; ++i) {
		const vrx_logical_pass_t *p        = d->passes + i;
		uint32_t                  previous = UINT32_MAX;
		for (uint32_t j = 0; j < p->phase_count; ++j) {
			const vrx_logical_phase_t *phase = p->phases + j;
			for (uint32_t k = 0; k < phase->group_count; ++k) {
				uint32_t id = vrx_work_index(g->logical, phase->groups[k]);
				if (previous != UINT32_MAX && !work_graph_link(&g->graph, previous, id, VRX_DEP_ORDER))
					return vrx_graph_exhausted();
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

static bool order(vrx_analysis_t *g, bool live_only)
{
	if (work_graph_order(&g->graph, g->logical->groups, live_only))
		return true;
	const work_arc *a = work_graph_cycle(&g->graph);
	return vrx_logical_fail("dependency cycle", work(g, a->before), 0, work(g, a->after), 0);
}

bool vrx_graph_cull(vrx_analysis_t *g)
{
	work_graph_live(&g->graph, VRX_DEP_RAW);
	if (!work_graph_bridge(&g->graph, VRX_DEP_ORDER))
		return vrx_graph_exhausted();
	return true;
}

static vrx_graph_t *publish(vrx_analysis_t *g)
{
	uint32_t count = g->graph.live_count;
	size_t   n     = 0;
	for (size_t i = 0; i < g->graph.arc_count; ++i) {
		work_arc a = g->graph.arcs[i];
		if (work_graph_active(&g->graph, a))
			++n;
	}
	vrx_graph_t             *graph    = malloc(sizeof(*graph));
	const vrx_work_group_t **schedule = calloc(count, sizeof(*schedule));
	vrx_dependency_t        *deps     = calloc(n, sizeof(*deps));
	if (!graph || (count && !schedule) || (n && !deps)) {
		free(graph);
		free(schedule);
		free(deps);
		vrx_graph_exhausted();
		return NULL;
	}
	for (uint32_t i = 0; i < count; ++i)
		schedule[i] = &g->logical->groups[g->graph.order[i]];
	n = 0;
	for (size_t i = 0; i < g->graph.arc_count; ++i) {
		work_arc a = g->graph.arcs[i];
		if (work_graph_active(&g->graph, a))
			deps[n++] = (vrx_dependency_t){work(g, a.before)->id, work(g, a.after)->id, a.reasons};
	}
	/* Reduce the publication copy only. Cycle witnesses and rollback
	 * depend on the original sequence of parallel arcs. */
	size_t used = work_combine_edges(deps, n);
	/* Do not retain duplicate arc capacity for the life of a plan. */
	if (used < n) {
		vrx_dependency_t *pairs = realloc(deps, used * sizeof(*pairs));
		if (!pairs) {
			free(deps);
			free(schedule);
			free(graph);
			vrx_graph_exhausted();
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
	for (size_t k = g->graph.nodes[node].outgoing; k; k = g->graph.arcs[k - 1].outgoing) {
		work_arc a = g->graph.arcs[k - 1];
		if ((a.reasons & VRX_DEP_ORDER) && g->graph.nodes[a.after].live)
			return true;
	}
	return false;
}

static vrx_execution_t *compact(const vrx_analysis_t *g)
{
	uint32_t count = g->graph.live_count;
	/* Frame and plan declarations cap the table at 65,536 operations. */
	vrx_execution_t *result = malloc(sizeof(*result) + count * sizeof(*result->steps));
	if (!result) {
		vrx_graph_exhausted();
		return NULL;
	}
	result->count = count;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t group   = g->graph.order[i];
		result->steps[i] = (vrx_step_t){group, order_after(g, group)};
	}
	return result;
}

bool vrx_graph_project(const vrx_logical_t *logical, const vrx_root_set_t *choices, uint32_t count,
vrx_graph_t **graphs, vrx_execution_t **executions)
{
	vrx_analysis_t g    = {.logical = logical};
	uint32_t       done = 0;
	if (!work_graph_init(&g.graph, logical->desc->work_count, count > 1)) {
		vrx_graph_exhausted();
		goto finish;
	}
	if (!sequence(&g) || !vrx_graph_dependencies(&g, choices, count) || !order(&g, false))
		goto finish;

	if (count > 1)
		work_graph_save(&g.graph);
	for (; done < count; ++done) {
		g.choice = done;
		if (done)
			work_graph_restore(&g.graph);
		if (!vrx_graph_select(&g) || !order(&g, true))
			break;
		if (graphs && !(graphs[done] = publish(&g)))
			break;
		if (executions && !(executions[done] = compact(&g))) {
			if (graphs)
				vrx_graph_free(graphs[done]);
			break;
		}
	}
finish:
	vrx_graph_free_uses(&g);
	work_graph_release(&g.graph);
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
