/* Timed boundaries for the 74f110c public graph fixture. The wrapped
 * calls are in different translation units from vrx_graph_project. */
#include "probe.h"
#include "graph/internal.h"

extern __typeof__(vrx_graph_dependencies) __real_vrx_graph_dependencies;
extern __typeof__(vrx_graph_select)       __real_vrx_graph_select;
extern __typeof__(vrx_graph_lifetimes)    __real_vrx_graph_lifetimes;

bool __wrap_vrx_graph_dependencies(vrx_analysis_t *g, const vrx_root_set_t *choices, uint32_t count)
{
	bool ok = __real_vrx_graph_dependencies(g, choices, count);
	mark_stage(CULL); /* Full sort through root selection and storage. */
	return ok;
}

bool __wrap_vrx_graph_select(vrx_analysis_t *g)
{
	bool ok = __real_vrx_graph_select(g);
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
