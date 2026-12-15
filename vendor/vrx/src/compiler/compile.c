#include "plan.h"
#include <stdlib.h>
#include <string.h>
#include "../backend/device.h"

void vrx_t2cmd_list_init(vrx_t2cmd_list_t *list)
{
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_free(vrx_t2cmd_list_t *list)
{
	free((void *)list->buffer);
	vrx_workspace_t *w = list->workspace;
	if (w) {
		vrx_schedule_free(&w->schedule);
		for (uint32_t i = 0; i < w->capacity; ++i)
			free(w->phases[i].batches);
		free(w->phases);
		free(w->copies.commands);
		free(w);
	}
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list)
{
	list->head          = 0;
	list->ring          = NULL;
	list->generation    = 0;
	list->staging_size  = 0;
	list->plan_revision = 0;
	list->stats         = (vrx_compile_stats_t){0};
}

static bool prepare_phases(vrx_workspace_t *w, const vrx_recording_t *r)
{
	if (w->capacity < r->phase_count) {
		vrx_phase_plan_t *p = realloc(w->phases, r->phase_count * sizeof(*p));
		if (!p)
			return false;
		memset(p + w->capacity, 0, (r->phase_count - w->capacity) * sizeof(*p));
		w->phases   = p;
		w->capacity = r->phase_count;
	}
	const vrx_schedule_t *s = &w->schedule;
	for (uint32_t i = 0; i < r->phase_count; ++i) {
		vrx_phase_plan_t *p     = w->phases + i;
		uint32_t          first = s->offsets[i];
		p->count                = s->offsets[i + 1] - first;
		p->entries              = p->count ? s->entries + first : NULL;
		p->scratch              = p->count ? s->scratch + first : NULL;
		p->order                = r->phases[i].order;
	}
	return true;
}

static bool serial(vrx_phase_plan_t *phases, uint32_t count, vrx_phase_job_t job, const vrx_inputs_t *inputs)
{
	for (uint32_t i = 0; i < count; ++i)
		if (!job(phases + i, inputs))
			return false;
	return true;
}

static uint64_t elapsed(uint64_t *start)
{
	uint64_t now = vrx_now_ns(), duration = now - *start;
	*start = now;
	return duration;
}

bool vrx_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode, vrx_dispatch_t dispatch)
{
	if (!list)
		return false;
	uint64_t start = vrx_now_ns();
	vrx_t2cmd_list_clear(list);
	if ((mode != VRX_COMPILE_OPTIMIZED && mode != VRX_COMPILE_REFERENCE) ||
	    !frame || !frame->recording || !frame->recording->generation)
		return false;
	const vrx_recording_t *r    = frame->recording;
	vrx_gring_allocator_t *ring = r->transforms->ring;
	if (!vrx_registry_active(r->resources, ring, r->generation) || !ring->mapped_base)
		return false;
	vrx_upload_plan_t *plan  = ring->uploads;
	bool               draws = false;
	for (size_t i = 0; i < r->limits.workers; ++i)
		draws |= r->workers[i].count != 0;
	vrx_uploads_prepare(plan, draws);
	if (!list->workspace)
		list->workspace = calloc(1, sizeof(*list->workspace));
	vrx_workspace_t     *w     = list->workspace;
	vrx_compile_stats_t *stats = &list->stats;
	if (!w || !vrx_schedule_gather(&w->schedule, r, stats))
		goto fail;
	uint64_t       stage = vrx_now_ns();
	vrx_snapshot_t snapshot;
	vrx_registry_resolve(r->resources, &snapshot);
	stats->resolve_ns = elapsed(&stage);
	bool shared_indexed;
	if (!vrx_validate_packets(w->schedule.entries, w->schedule.count, &snapshot, r->transforms, &shared_indexed))
		goto fail;
	stats->validate_ns = elapsed(&stage);
	vrx_schedule_partition(&w->schedule);
	if (!prepare_phases(w, r))
		goto fail;
	stats->peak_bytes += r->phase_count * sizeof(vrx_phase_plan_t);
	stats->partition_ns          = elapsed(&stage);
	const vrx_schedule_t *s      = &w->schedule;
	vrx_inputs_t          inputs = {
	         .snapshot       = &snapshot,
	         .mode           = mode,
	         .has_boundaries = s->has_boundaries,
	         .has_depth      = s->has_depth,
	         .state_batches  = mode == VRX_COMPILE_OPTIMIZED && shared_indexed && s->batchable_layout && !s->has_boundaries && !s->has_depth,
    };
	if (!dispatch(w->phases, w->schedule.phase_count, vrx_order_phase, &inputs))
		goto fail;
	stats->sort_ns = elapsed(&stage);
	if (!dispatch(w->phases, w->schedule.phase_count, vrx_batch_phase, &inputs))
		goto fail;
	stats->batch_ns = elapsed(&stage);
	if (!vrx_allocate_tables(w, ring, stats))
		goto fail;
	stats->allocate_ns = elapsed(&stage);
	for (uint32_t i = 0; i < r->phase_count; ++i)
		vrx_gather_instances(w->phases + i, ring);
	stats->instance_ns = elapsed(&stage);
	if (!vrx_uploads_freeze(plan, mode == VRX_COMPILE_OPTIMIZED) || !vrx_plan_copies(&w->copies, ring, mode))
		goto fail;
	stats->copy_ns = elapsed(&stage);
	if (!vrx_emit(list, &snapshot))
		goto fail;
	stats->emit_ns      = elapsed(&stage);
	list->ring          = ring;
	list->generation    = ring->generation;
	list->staging_size  = plan->used.staging;
	list->plan_revision = plan->revision;
	vrx_gring_get_usage(ring, &stats->requested_copies, &stats->useful_bytes);
	stats->peak_bytes += vrx_uploads_working_bytes(plan) + r->transforms->capacity + list->head + w->copies.count * sizeof(*w->copies.commands);
	stats->compile_ns = vrx_now_ns() - start;
	return true;
fail:
	vrx_uploads_rollback(plan);
	vrx_t2cmd_list_clear(list);
	return false;
}

bool vrx_frame_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode)
{
	return vrx_compile(frame, list, mode, serial);
}
