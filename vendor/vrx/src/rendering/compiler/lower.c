#include "plan.h"
#include "../recording/declarations.h"
#include "../resources/compute.h"
#include "execution.h"
#include "../../core/array.h"
#include <stdlib.h>
#include <string.h>

bool vrx_check_device_group(const vrx_recording_t *r, const vrx_snapshot_t *snapshot, const vrx_work_group_t *group, uint32_t i)
{
	const vrx_work_t   *w   = group->work;
	const vrx_access_t *a   = group->accesses;
	vrx_work_input_t   *out = r->joined->payloads + i;
	if (w->kind == VRX_WORK_COPY) {
		if (!vrx_registry_pin_copy(r->resources, a[0].range.buffer, a[1].range.buffer))
			return vrx_logical_fail("invalid scheduled buffer copy", w, a[0].version, NULL, a[1].version);
		out->copy = (vrx_scheduled_copy_t){.source = a[0].range.buffer, .destination = a[1].range.buffer};
	} else if (!vrx_pin_dispatch(r->resources, snapshot->device.compute, group, &out->dispatch))
		return vrx_logical_fail("invalid compute pipeline, group count or storage bindings", w, group->access_count ? a[0].version : 0, NULL, group->access_count ? a[group->access_count - 1].version : 0);
	return true;
}

static bool check_groups(const vrx_logical_t *logical, const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	for (uint32_t i = 0; i < logical->desc->work_count; i++) {
		const vrx_work_group_t *group = logical->groups + i;
		if (group->work->kind != VRX_WORK_RENDER && !vrx_check_device_group(r, snapshot, group, i))
			return false;
	}
	return true;
}

/* Validate all ordered groups before selecting live spans. */
static bool order_phase_draws(vrx_schedule_t *s, const vrx_logical_t *logical)
{
	const vrx_logical_desc_t *d = logical->desc;
	for (uint32_t i = 0; i < d->pass_count; i++) {
		const vrx_logical_pass_t *pass = d->passes + i;
		for (uint32_t j = 0; j < pass->phase_count; j++) {
			const vrx_logical_phase_t *phase = pass->phases + j;
			uint64_t                   next  = 0;
			for (uint32_t k = 0; k < phase->group_count; k++) {
				uint32_t          group = vrx_work_index(logical, phase->groups[k]);
				const vrx_work_t *w     = d->work + group;
				uint32_t          first = s->offsets[group], n = s->offsets[group + 1] - first;
				if (!n)
					continue;
				vrx_phase_plan_t span = {.entries = s->entries + first, .scratch = s->scratch + first, .count = n};
				uint64_t         varying;
				if (!vrx_sequence(&span, &varying) || span.entries->packet->sequence < next)
					return vrx_logical_fail("conflicting phase sequence", w, 0, NULL, 0);
				for (uint32_t a = 1; a < n; a++)
					if (span.entries[a].packet->flags & VRX_BOUNDARY_BEFORE)
						return vrx_logical_fail("boundary inside render group", w, 0, NULL, 0);
				next = (uint64_t)span.entries[n - 1].packet->sequence + 1;
				if (span.entries != s->entries + first)
					memcpy(s->entries + first, span.entries, n * sizeof(*s->entries));
			}
		}
	}
	return true;
}

static bool reserve_passes_and_phases(vrx_schedule_t *s, uint32_t count)
{
	if (count <= s->graph_capacity)
		return true;
	vrx_pass_t *passes = realloc(s->graph_passes, count * sizeof(*passes));
	if (!passes)
		return false;
	s->graph_passes          = passes;
	vrx_phase_desc_t *phases = realloc(s->graph_phases, count * sizeof(*phases));
	if (!phases)
		return false;
	s->graph_phases   = phases;
	s->graph_capacity = count;
	return true;
}

/* Preserve every live group at its exact index in the graph schedule. */
static bool lower_live_groups(vrx_schedule_t *s, const vrx_logical_t *logical, const vrx_execution_t *graph, const vrx_recording_t *r)
{
	vrx_upload_plan_t         *plan     = r->ring->uploads;
	const vrx_plan_schedule_t *compiled = r->plan.schedule;
	uint32_t                   renders  = 0;
	for (uint32_t i = 0; i < graph->count; ++i)
		renders += logical->groups[graph->steps[i].group].work->kind == VRX_WORK_RENDER;
	vrx_array_result_t operations = vrx_array_reserve(plan->operations, &plan->operation_capacity, graph->count, 0, sizeof(*plan->operations));
	if (operations.error)
		return vrx_logical_fail("operation schedule allocation failed", NULL, 0, NULL, 0);
	plan->operations      = operations.data;
	plan->operation_count = graph->count;
	if (!reserve_passes_and_phases(s, renders))
		return vrx_logical_fail("graph schedule allocation failed", NULL, 0, NULL, 0);

	vrx_version_id_t stored = 0;
	uint32_t         count = 0, passes = 0, phases = 0, pass_end = 0;
	bool             join = false;
	for (uint32_t i = 0; i < graph->count; ++i) {
		uint32_t                index = graph->steps[i].group;
		const vrx_work_group_t *group = logical->groups + index;
		const vrx_work_input_t *input = r->joined->payloads + index;
		const vrx_work_t       *w     = group->work;
		vrx_operation_t        *op    = plan->operations + i;
		op->kind                      = w->kind;
		if (w->kind == VRX_WORK_COPY) {
			op->copy               = input->copy;
			op->copy.join_previous = join && !group->observable;
			join                   = !group->observable && !graph->steps[i].order_after;
			continue;
		}
		join = false;
		if (w->kind == VRX_WORK_COMPUTE) {
			op->dispatch = input->dispatch;
			continue;
		}
		op->render = (vrx_scheduled_render_t){.work = w->id, .continuation = i < pass_end};
		if (!op->render.continuation) {
			vrx_plan_pass_t span;
			if (compiled)
				span = compiled->passes[passes];
			else if (!vrx_physical_pass(logical, graph, i, &stored, &span))
				return false;
			pass_end                  = i + span.group_count;
			op->render.color          = span.color;
			op->render.target         = span.target;
			s->graph_passes[passes++] = (vrx_pass_t){span.color, span.target, phases, span.group_count};
		}
		s->graph_phases[phases++] = (vrx_phase_desc_t){group->order};
		uint32_t n                = input->render.group.draw_count;
		if (n) {
			uint32_t first = s->offsets[index];
			memcpy(s->scratch + count, s->entries + first, n * sizeof(*s->entries));
			count += n;
		}
	}
	for (uint32_t i = 0; i < logical->desc->root_count; ++i) {
		vrx_version_id_t     id = logical->desc->roots[i].version;
		const vrx_version_t *v  = logical->desc->versions + vrx_version_index(logical, id);
		if (v->extent.kind == VRX_BUFFER_RANGE && v->origin == VRX_PRODUCED && vrx_registry_gpu_range(r->resources, v->extent.buffer))
			continue;
		if (id != stored)
			return vrx_logical_fail("unavailable frame output", NULL, id, NULL, stored);
	}

	/* All declaration offsets have now been consumed. Publish only live
	 * spans to phase jobs, ordered table allocation and the T2 writer. */
	vrx_entry_t *tmp = s->entries;
	s->entries       = s->scratch;
	s->scratch       = tmp;
	s->passes        = s->graph_passes;
	s->phases        = s->graph_phases;
	s->pass_count    = passes;
	s->phase_count   = phases;
	s->count         = count;
	s->offsets[0]    = 0;
	uint32_t phase   = 0;
	for (uint32_t i = 0; i < graph->count; ++i) {
		uint32_t index = graph->steps[i].group;
		if (logical->groups[index].work->kind == VRX_WORK_RENDER) {
			s->offsets[phase + 1] = s->offsets[phase] + r->joined->payloads[index].render.group.draw_count;
			++phase;
		}
	}
	return true;
}

bool vrx_lower_graph_schedule(vrx_schedule_t *s, const vrx_recording_t *r, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	const vrx_execution_plan_t *p       = r->plan.plan;
	vrx_logical_t              *fresh   = p ? NULL : vrx_expand_recording(r->joined);
	const vrx_logical_t        *logical = p ? p->logical : fresh;
	if (!logical)
		return false;
	vrx_execution_t       *built = NULL;
	const vrx_execution_t *graph = NULL;
	if ((p ? vrx_instantiate(r, snapshot) : check_groups(logical, r, snapshot)) && order_phase_draws(s, logical)) {
		if (p)
			graph = p->projections[r->plan.choice].execution;
		else
			graph = built = vrx_build_compact_schedule(logical);
	}
	bool ok = graph && lower_live_groups(s, logical, graph, r);
	if (ok) {
		stats->declared_groups = r->group_count;
		stats->live_groups     = graph->count;
		stats->render_groups   = s->phase_count;
		stats->peak_bytes += s->pass_count * sizeof(vrx_pass_t) + s->phase_count * sizeof(vrx_phase_desc_t);
	}
	free(built);
	vrx_logical_free(fresh);
	return ok;
}
