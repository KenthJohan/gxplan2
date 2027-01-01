/* Independently inspect every successfully lowered recording, including
 * clear-only, target-free, fully culled and recompiled frames. Test only. */
#include "../../src/rendering/compiler/schedule.h"
#include "../../src/rendering/recording/declarations.h"
#include "passes.h"
#include <vrx.h>
#include <assert.h>

extern __typeof__(vrx_lower_graph_schedule) __real_vrx_lower_graph_schedule;

bool __wrap_vrx_lower_graph_schedule(vrx_schedule_t *s, const vrx_recording_t *r,
const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	if (!__real_vrx_lower_graph_schedule(s, r, snapshot, stats))
		return false;
	vrx_logical_t     *logical = r->plan.plan ? NULL : vrx_expand_recording(r->joined);
	vrx_graph_t       *fresh   = logical ? vrx_graph_build(logical) : NULL;
	const vrx_graph_t *graph   = r->plan.plan ? r->plan.schedule->graph : fresh;
	assert(graph && graph->live_count == stats->live_groups);
	assert(r->joined->desc.work_count == stats->declared_groups);
	const vrx_upload_plan_t *plan = r->ring->uploads;
	assert(plan->operation_count == graph->live_count);
	uint32_t                phase = 0, pass = 0;
	const vrx_attachment_t *previous = NULL;
	for (uint32_t i = 0; i < graph->live_count; ++i) {
		const vrx_work_group_t *group = graph->schedule[i];
		const vrx_work_t       *work  = group->work;
		const vrx_operation_t  *op    = plan->operations + i;
		assert(op->kind == work->kind);
		if (!work->render) {
			previous = NULL;
			continue;
		}
		assert(op->render.work == work->id && s->phases[phase].order == group->order);
		const vrx_attachment_t *a    = work->render->attachments;
		bool                    join = MERGE_PASSES && previous && !group->observable && a->load == VRX_LOAD;
		assert(join == op->render.continuation);
		if (!join) {
			assert(pass < s->pass_count && s->passes[pass].first_phase == phase);
			vrx_color_attachment_t color = s->passes[pass++].color;
			assert(color.load == a->load && !memcmp(color.clear, a->clear, sizeof(a->clear)));
		} else
			assert(previous->store == VRX_STORE && previous->output == a->input);
		const vrx_pass_t *span = s->passes + pass - 1;
		assert(++phase <= span->first_phase + span->phase_count);
		if (phase == span->first_phase + span->phase_count)
			assert(span->color.store == a->store);
		previous = group->observable ? NULL : a;
	}
	assert(pass == s->pass_count && phase == s->phase_count && phase == stats->render_groups);
	vrx_graph_free(fresh);
	vrx_logical_free(logical);
	return true;
}
