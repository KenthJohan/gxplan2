/* Independently inspect every successfully lowered recording, including
 * clear-only, target-free, fully culled and recompiled frames. Test only. */
#include "../../src/compiler/schedule.h"
#include "../../src/recording/graph.h"
#include <vrx.h>
#include <assert.h>

extern __typeof__(vrx_schedule_graph) __real_vrx_schedule_graph;

bool __wrap_vrx_schedule_graph(vrx_schedule_t *s, const vrx_recording_t *r,
const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	if (!__real_vrx_schedule_graph(s, r, snapshot, stats))
		return false;
	vrx_logical_t     *logical = r->plan.plan ? NULL : vrx_expand_recording(r->joined);
	vrx_graph_t       *fresh   = logical ? vrx_graph_build(logical) : NULL;
	const vrx_graph_t *graph   = r->plan.plan ? r->plan.schedule->graph : fresh;
	assert(graph && graph->live_count == stats->live_groups);
	assert(r->joined->desc.work_count == stats->declared_groups);
	const vrx_upload_plan_t *plan = r->ring->uploads;
	assert(plan->operation_count == graph->live_count);
	for (uint32_t i = 0; i < graph->live_count; ++i) {
		const vrx_work_t      *work = graph->schedule[i]->work;
		const vrx_operation_t *op   = plan->operations + i;
		assert(op->kind == work->kind);
		if (work->kind == VRX_WORK_RENDER)
			assert(op->render.work == work->id);
	}
	vrx_graph_free(fresh);
	vrx_logical_free(logical);
	return true;
}
