/* Timed boundaries for the 74f110c public graph fixture. The wrapped
 * calls are in different translation units from vrx_graph_project. */
#include "probe.h"
#include "constraints/internal.h"

extern __typeof__(vrx_graph_declare)   __real_vrx_graph_declare;
extern __typeof__(vrx_graph_hazards)   __real_vrx_graph_hazards;
extern __typeof__(vrx_graph_lifetimes) __real_vrx_graph_lifetimes;

bool __wrap_vrx_graph_declare(vrx_analysis_t *g, vrx_choices_t choices)
{
	bool ok = __real_vrx_graph_declare(g, choices);
	mark_stage(CULL); /* Full sort through root selection and storage. */
	return ok;
}

bool __wrap_vrx_graph_hazards(vrx_analysis_t *g, uint32_t count)
{
	bool ok = __real_vrx_graph_hazards(g, count);
	mark_stage(SCHEDULE); /* Live sort and publication of sorted pairs. */
	return ok;
}

bool __wrap_vrx_graph_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph)
{
	mark_stage(PUBLISH);
	bool ok = __real_vrx_graph_lifetimes(g, graph);
	mark_stage(CLEANUP);
	return ok;
}
