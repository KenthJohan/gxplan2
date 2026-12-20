/* Compare the two projections for every fixture in the public graph suite.
 * Link this probe only in the private schedule builds. */
#include "graph/execution.h"
#include <vrx.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

vrx_graph_t *__real_vrx_graph_build(const vrx_logical_t *);
vrx_graph_t *__wrap_vrx_graph_build(const vrx_logical_t *logical)
{
	vrx_graph_t *g = __real_vrx_graph_build(logical);
	char         expected[512];
	snprintf(expected, sizeof(expected), "%s", vrx_logical_error());
	vrx_execution_t *live = vrx_execution_build(logical);
	assert(!!g == !!live && !strcmp(vrx_logical_error(), expected));
	if (!g)
		return NULL;
	assert(live->count == g->live_count);
	for (uint32_t i = 0; i < live->count; ++i) {
		const vrx_step_t       *step  = live->steps + i;
		const vrx_work_group_t *group = g->schedule[i];
		assert(logical->groups + step->group == group);
		bool cut = false;
		if (group->work->kind == VRX_WORK_COPY)
			for (size_t j = 0; j < g->dependency_count; ++j)
				if (g->dependencies[j].before == group->work->id && (g->dependencies[j].reasons & VRX_DEP_ORDER))
					cut = true;
		assert(cut == step->order_after);
	}
	free(live);
	return g;
}
