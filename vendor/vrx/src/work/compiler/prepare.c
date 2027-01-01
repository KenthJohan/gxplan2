#include "internal.h"

size_t work_find_operation_rank(const work_build *g, work_id id)
{
	size_t lo = 0, hi = g->graph.count;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		if (operation_id_at_rank(g, mid) == id)
			return mid;
		if (operation_id_at_rank(g, mid) < id)
			lo = mid + 1;
		else
			hi = mid;
	}
	return SIZE_MAX;
}

/* The sorted operation table makes the rank its own ready key. */
typedef work_arc            work_edge;
typedef const work_step    *work_keys;
typedef work_build          work_domain;
typedef const work_program *work_declarations;
typedef work_binding        work_storage;

static inline work_index work_graph_key(work_keys keys, work_index i)
{
	(void)keys;
	return i;
}

#include "../graph/compile.h"

static bool report_cycle(work_build *g, const work_arc *a)
{
	g->error = (work_diagnostic){WORK_CYCLE, "dependency cycle", operation_id_at_rank(g, a->before), operation_id_at_rank(g, a->after), a->reasons};
	return false;
}

/* Exit operands still name definitions here. Imports need no producer. */
static bool seed_roots(work_build *g, size_t choice)
{
	(void)choice;
	for (size_t i = 0; i < g->graph.count; ++i)
		if (g->steps[i].operation->event_count)
			work_graph_seed(&g->graph, i);
	for (size_t i = 0; i < g->plan.output_count; ++i) {
		work_exit out = g->plan.outputs[i];
		for (size_t j = 0; j < out.output->read.region.count; ++j) {
			size_t writer = g->definitions[out.reads[j]].writer;
			if (writer != SIZE_MAX)
				work_graph_seed(&g->graph, writer);
		}
	}
	return true;
}

static bool stage_dependencies(work_build *g, size_t choice, size_t prefix)
{
	(void)choice;
	work_plan *p    = &g->plan;
	p->dependencies = calloc(prefix, sizeof(*p->dependencies));
	if (prefix && !p->dependencies)
		return report_exhaustion(g);
	p->dependency_count = prefix;
	for (size_t i = 0; i < prefix; ++i) {
		work_arc a         = g->graph.arcs[i];
		p->dependencies[i] = (work_dependency){{operation_id_at_rank(g, a.before), operation_id_at_rank(g, a.after)}, a.reasons};
	}
	return true;
}

bool work_prepare_schedule(work_build *g, const work_program *p, work_binding binding, work_profile profile)
{
	static const work_graph_search search = {
	.assess_order         = work_assess_storage_order,
	.add_constraint       = work_add_storage_constraint,
	.report_storage_cycle = work_report_storage_cycle,
	};
	static const work_graph_rules rules = {
	.data                 = WORK_DATA,
	.order                = WORK_ORDER,
	.combine_edges        = work_combine_edges,
	.declare_dependencies = work_declare_dependencies,
	.report_cycle         = report_cycle,
	.report_exhaustion    = report_exhaustion,
	.seed_roots           = seed_roots,
	.prepare_storage      = work_bind_live_cells,
	.search               = &search,
	.stage_projection     = stage_dependencies,
	};
	if ((p->version_count && !p->versions) || (p->operation_count && (!p->operations || !p->valid)) ||
	    (p->order_count && !p->order) || (p->output_count && !p->outputs))
		return fail(g, WORK_INVALID, "program arrays or domain validator", 0, 0);
	size_t n = p->operation_count;
	if (n > (SIZE_MAX - 1) / 2)
		return report_exhaustion(g);
	g->steps = calloc(n, sizeof(*g->steps));
	if (n && !g->steps)
		return report_exhaustion(g);
	work_graph_input input = {.count = n, .choices = 1, .keys = g->steps, .declarations = p, .storage = binding};
	return work_graph_compile(g, &input, &rules) && work_score_initial(g, profile);
}
