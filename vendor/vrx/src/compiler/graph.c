#include "plan.h"
#include "../recording/graph.h"
#include "../resources/compute.h"
#include "execution.h"
#include <stdlib.h>
#include <string.h>

/* Validate ordering and every device operand before liveness. Keep the
 * resolved dispatch for lowering so pinning and range checks happen once. */
static bool check_groups(vrx_schedule_t *s, const vrx_logical_t *logical, const vrx_recording_t *r,
const vrx_snapshot_t *snapshot)
{
	const vrx_logical_desc_t *d = logical->desc;
	for (uint32_t i = 0; i < d->work_count; i++) {
		const vrx_work_group_t *group = logical->groups + i;
		const vrx_work_t       *w     = group->work;
		const vrx_access_t     *a     = group->accesses;
		if (w->kind == VRX_WORK_COPY) {
			if (!vrx_registry_pin_copy(r->resources, a[0].range.buffer, a[1].range.buffer))
				return vrx_logical_fail("invalid scheduled buffer copy", w, a[0].version, NULL, a[1].version);
		} else if (w->kind == VRX_WORK_COMPUTE) {
			if (!vrx_pin_dispatch(r->resources, snapshot->device.compute, group, &r->joined->dispatches[i]))
				return vrx_logical_fail("invalid compute pipeline, group count or storage bindings", w, group->access_count ? a[0].version : 0, NULL, group->access_count ? a[group->access_count - 1].version : 0);
		} else {
			for (size_t j = 0; j < group->access_count; j++)
				if (a[j].role == VRX_ACCESS_SAMPLED && a[j].range.texture.texture.id == r->target.texture.id)
					return vrx_logical_fail("cannot sample frame color", w, a[j].version, NULL, 0);
		}
	}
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

static bool reserve(vrx_schedule_t *s, uint32_t count)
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

bool vrx_physical_color(const vrx_work_t *work, vrx_version_id_t *stored, vrx_color_attachment_t *color)
{
	const vrx_attachment_t *a = work->render->attachments;
	if (a->load == VRX_LOAD && a->input != *stored)
		return vrx_logical_fail("selected attachment version is not stored", work, a->input, NULL, *stored);
	*stored = a->store == VRX_STORE ? a->output : 0;
	*color  = (vrx_color_attachment_t){.load = a->load, .store = a->store};
	memcpy(color->clear, a->clear, sizeof(color->clear));
	return true;
}

/* Preserve every live group at its exact index in the graph schedule. */
static bool lower(vrx_schedule_t *s, const vrx_logical_t *logical, const vrx_execution_t *graph, const vrx_recording_t *r)
{
	vrx_upload_plan_t *plan    = r->ring->uploads;
	uint32_t           renders = 0;
	for (uint32_t i = 0; i < graph->count; ++i)
		renders += logical->groups[graph->steps[i].group].work->kind == VRX_WORK_RENDER;
	if (graph->count > plan->operation_capacity) {
		vrx_operation_t *p = realloc(plan->operations, graph->count * sizeof(*p));
		if (!p)
			return vrx_logical_fail("operation schedule allocation failed", NULL, 0, NULL, 0);
		plan->operations         = p;
		plan->operation_capacity = graph->count;
	}
	plan->operation_count = graph->count;
	if (!reserve(s, renders))
		return vrx_logical_fail("graph schedule allocation failed", NULL, 0, NULL, 0);

	vrx_version_id_t stored = 0;
	uint32_t         count = 0, passes = 0;
	bool             join = false;
	for (uint32_t i = 0; i < graph->count; ++i) {
		const vrx_work_group_t *group = logical->groups + graph->steps[i].group;
		const vrx_work_t       *w     = group->work;
		vrx_operation_t        *op    = plan->operations + i;
		op->kind                      = w->kind;
		if (w->kind == VRX_WORK_COPY) {
			const vrx_access_t *a   = group->accesses;
			vrx_buffer_slice_t  src = a[0].range.buffer, dst = a[1].range.buffer;
			op->copy = (vrx_scheduled_copy_t){.source = src, .destination = dst, .join_previous = join && !group->observable};
			join     = !group->observable && !graph->steps[i].order_after;
			continue;
		}
		join = false;
		if (w->kind == VRX_WORK_COMPUTE) {
			op->dispatch = r->joined->dispatches[graph->steps[i].group];
			continue;
		}
		vrx_color_attachment_t color;
		if (!vrx_physical_color(w, &stored, &color))
			return false;
		op->render.work           = w->id;
		op->render.color          = color;
		s->graph_passes[passes]   = (vrx_pass_t){color, passes, 1};
		s->graph_phases[passes++] = (vrx_phase_desc_t){group->order};
		uint32_t n                = w->render->draw_count;
		if (n) {
			uint32_t first = s->offsets[group - logical->groups];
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
	s->pass_count = s->phase_count = passes;
	s->count                       = count;
	s->offsets[0]                  = 0;
	uint32_t phase                 = 0;
	for (uint32_t i = 0; i < graph->count; ++i) {
		const vrx_work_t *w = logical->groups[graph->steps[i].group].work;
		if (w->kind == VRX_WORK_RENDER) {
			s->offsets[phase + 1] = s->offsets[phase] + w->render->draw_count;
			++phase;
		}
	}
	return true;
}

bool vrx_schedule_graph(vrx_schedule_t *s, const vrx_recording_t *r, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	vrx_logical_t *logical = vrx_expand_recording(r->joined);
	if (!logical)
		return false;
	vrx_execution_t *graph = NULL;
	if (check_groups(s, logical, r, snapshot))
		graph = vrx_execution_build(logical);
	bool ok = graph && lower(s, logical, graph, r);
	if (ok) {
		stats->declared_groups = r->group_count;
		stats->live_groups     = graph->count;
		stats->peak_bytes += s->pass_count * (sizeof(vrx_pass_t) + sizeof(vrx_phase_desc_t));
	}
	free(graph);
	vrx_logical_free(logical);
	return ok;
}
