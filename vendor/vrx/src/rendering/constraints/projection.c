#include "internal.h"

typedef vrx_analysis_t work_domain;
typedef vrx_choices_t  work_declarations;
typedef uint32_t       work_storage; /* Number of indexed version ranges. */
#include "../../work/graph/compile.h"

static bool report_cycle(vrx_analysis_t *g, const work_arc *a)
{
	const vrx_work_group_t *groups = g->logical->groups;
	return vrx_logical_fail("dependency cycle", groups[a->before].work, 0, groups[a->after].work, 0);
}

static vrx_graph_t *build_inspection_graph(vrx_analysis_t *g, size_t prefix)
{
	uint32_t                 count    = g->graph.live_count;
	vrx_graph_t             *graph    = malloc(sizeof(*graph));
	const vrx_work_group_t **schedule = calloc(count, sizeof(*schedule));
	vrx_dependency_t        *deps;
	size_t                   n;
	if (!graph || (count && !schedule) || !work_graph_pairs(&g->graph, g->logical->groups, prefix, &deps, &n)) {
		free(graph);
		free(schedule);
		vrx_report_graph_exhaustion(g);
		return NULL;
	}
	for (uint32_t i = 0; i < count; ++i)
		schedule[i] = &g->logical->groups[g->graph.order[i]];
	*graph = (vrx_graph_t){.schedule = schedule, .live_count = count, .dependencies = deps, .dependency_count = n};
	if (!vrx_build_region_lifetimes(g, graph)) {
		vrx_graph_free(graph);
		return NULL;
	}
	return graph;
}

static vrx_execution_t *collect_compact_steps(vrx_analysis_t *g)
{
	uint32_t count = g->graph.live_count;
	/* Frame and plan declarations cap the table at 65,536 operations. */
	vrx_execution_t *result = malloc(sizeof(*result) + count * sizeof(*result->steps));
	if (!result) {
		vrx_report_graph_exhaustion(g);
		return NULL;
	}
	result->count = count;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t group = g->graph.order[i];
		bool     cut   = g->logical->groups[group].work->kind == VRX_WORK_COPY &&
		           work_graph_outgoing(&g->graph, group, VRX_DEP_ORDER);
		result->steps[i] = (vrx_step_t){group, cut};
	}
	return result;
}

static bool stage_projection(vrx_analysis_t *g, size_t choice, size_t prefix)
{
	vrx_projection_t result = {0};
	if (g->output != VRX_COMPACT && !(result.graph = build_inspection_graph(g, prefix)))
		return false;
	if (g->output != VRX_INSPECTION && !(result.execution = collect_compact_steps(g))) {
		vrx_graph_free(result.graph);
		return false;
	}
	g->projections[choice] = result;
	return true;
}

void vrx_projection_free(vrx_projection_t projection)
{
	vrx_graph_free(projection.graph);
	free(projection.execution);
}

static void discard_projection(vrx_analysis_t *g, size_t choice)
{
	vrx_projection_free(g->projections[choice]);
}

bool vrx_build_render_projections(const vrx_logical_t *logical, vrx_choices_t choices,
vrx_graph_output_t output, vrx_projection_t *projections)
{
	/* Preserve parallel arcs. No storage alternatives are permitted. */
	static const work_graph_rules rules = {
	.data                 = VRX_DEP_RAW,
	.order                = VRX_DEP_ORDER,
	.declare_dependencies = vrx_declare_render_dependencies,
	.report_cycle         = report_cycle,
	.report_exhaustion    = vrx_report_graph_exhaustion,
	.seed_roots           = vrx_seed_render_roots,
	.prepare_storage      = vrx_resolve_storage_hazards,
	.stage_projection     = stage_projection,
	.discard_projection   = discard_projection,
	};
	vrx_analysis_t   g     = {.logical = logical, .output = output, .projections = projections};
	work_graph_input input = {.count = logical->desc->work_count, .choices = choices.count, .keys = logical->groups, .declarations = choices, .storage = logical->desc->version_count};
	bool             ok    = work_graph_compile(&g, &input, &rules);
	vrx_graph_free_uses(&g);
	work_graph_release(&g.graph);
	return ok;
}

static vrx_projection_t build_single_projection(const vrx_logical_t *logical, vrx_graph_output_t output)
{
	vrx_root_set_t   choice = {logical->desc->roots, logical->desc->root_count};
	vrx_projection_t result;
	if (!vrx_build_render_projections(logical, (vrx_choices_t){&choice, 1}, output, &result))
		return (vrx_projection_t){0};
	return result;
}

vrx_graph_t *vrx_graph_build(const vrx_logical_t *logical)
{
	if (!logical) {
		vrx_logical_fail("missing logical declarations", NULL, 0, NULL, 0);
		return NULL;
	}
	return build_single_projection(logical, VRX_INSPECTION).graph;
}

vrx_execution_t *vrx_build_compact_schedule(const vrx_logical_t *logical)
{
	return build_single_projection(logical, VRX_COMPACT).execution;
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
