#include "plan.h"
#include "execution.h"
#include "../resources/compute.h"
#include "../recording/declarations.h"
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

static bool prepare_phases(vrx_workspace_t *w)
{
	const vrx_schedule_t *s = &w->schedule;
	if (w->capacity < s->phase_count) {
		vrx_phase_plan_t *p = realloc(w->phases, s->phase_count * sizeof(*p));
		if (!p)
			return false;
		memset(p + w->capacity, 0, (s->phase_count - w->capacity) * sizeof(*p));
		w->phases   = p;
		w->capacity = s->phase_count;
	}
	for (uint32_t i = 0; i < s->phase_count; ++i) {
		vrx_phase_plan_t *p     = w->phases + i;
		uint32_t          first = s->offsets[i];
		p->count                = s->offsets[i + 1] - first;
		p->entries              = p->count ? s->entries + first : NULL;
		p->scratch              = p->count ? s->scratch + first : NULL;
		p->order                = s->phases[i].order;
	}
	return true;
}

/* Keep the reduction bounded and independent of encoder count. Each
 * invocation owns its result slot. No compiler atomics or per-packet jobs. */
typedef struct {
	vrx_workspace_t             *workspace;
	const vrx_gring_allocator_t *ring;
	const vrx_snapshot_t        *snapshot;
	vrx_order_inputs_t           ordering;
	uint32_t                     count;
	bool                         shared[VRX_MAX_JOBS];
	const vrx_packet_t          *invalid[VRX_MAX_JOBS];
} jobs_t;

static uint32_t cut(uint32_t n, uint32_t i, uint32_t count)
{
	return (uint64_t)n * i / count;
}

static bool run(jobs_t *jobs, const vrx_executor_t *executor, uint32_t work, uint32_t threshold, uint32_t units, vrx_compile_job_t job)
{
	if (!executor || work < threshold || units < 2) {
		jobs->count = 1;
		return job(jobs, 0);
	}
	jobs->count = executor->workers < VRX_MAX_JOBS ? executor->workers : VRX_MAX_JOBS;
	if (jobs->count > units)
		jobs->count = units;
	return executor->dispatch(executor->user, jobs->count, job, jobs);
}

static bool validate(void *context, uint32_t i)
{
	jobs_t               *jobs    = context;
	const vrx_schedule_t *s       = &jobs->workspace->schedule;
	const vrx_entry_t    *entries = s->entries;
	size_t                count   = s->count;
	if (jobs->count > 1) {
		uint32_t first = cut(count, i, jobs->count);
		entries += first;
		count = cut(count, i + 1, jobs->count) - first;
	}
	jobs->invalid[i] = vrx_validate_packets(entries, count, jobs->snapshot, &jobs->shared[i]);
	return !jobs->invalid[i];
}

static bool validate_all(jobs_t *jobs, const vrx_executor_t *executor, uint32_t threshold, bool *shared)
{
	const vrx_schedule_t *s = &jobs->workspace->schedule;
	if (!run(jobs, executor, s->count, threshold, s->count, validate))
		return false;
	/* A constant geometry within each slice need not be the same across slices. */
	*shared = jobs->shared[0];
	for (uint32_t i = 1; *shared && i < jobs->count; ++i) {
		const vrx_indexed_packet_t *first = vrx_payload(s->entries[0].packet);
		const vrx_indexed_packet_t *other = vrx_payload(s->entries[cut(s->count, i, jobs->count)].packet);
		*shared                           = jobs->shared[i] && vrx_compare_geometry(&first->geometry, &other->geometry) == 0;
	}
	return true;
}

static bool order(void *context, uint32_t i)
{
	jobs_t          *jobs = context;
	vrx_workspace_t *w    = jobs->workspace;
	for (; i < w->schedule.phase_count; i += jobs->count)
		if (!vrx_order_phase(&w->phases[i], &jobs->ordering))
			return false;
	return true;
}

static bool batch(void *context, uint32_t i)
{
	jobs_t                  *jobs   = context;
	vrx_workspace_t         *w      = jobs->workspace;
	const vrx_batch_limits_t limits = {
	.max_instances = jobs->snapshot->device.max_instances,
	.storage_bytes = jobs->snapshot->uploads->limits.storage_bytes,
	.combine       = jobs->ordering.optimized};
	for (; i < w->schedule.phase_count; i += jobs->count)
		if (!vrx_batch_phase(&w->phases[i], limits))
			return false;
	return true;
}

static bool instances(void *context, uint32_t i)
{
	jobs_t  *jobs = context;
	uint32_t n    = jobs->workspace->schedule.count;
	return vrx_gather_instances(jobs->workspace, jobs->ring, jobs->snapshot, cut(n, i, jobs->count), cut(n, i + 1, jobs->count));
}

/* Phases are indivisible and striped across jobs. Only the work off
 * the longest stripe can pay for dispatch and completion. */
static uint32_t phase_work(const vrx_workspace_t *w, const vrx_executor_t *executor)
{
	const vrx_schedule_t *s = &w->schedule;
	if (!executor || s->phase_count < 2)
		return 0;
	uint32_t loads[VRX_MAX_JOBS] = {0}, largest = 0;
	uint32_t jobs = executor->workers < VRX_MAX_JOBS ? executor->workers : VRX_MAX_JOBS;
	for (uint32_t i = 0; i < s->phase_count; ++i) {
		uint32_t load = loads[i % jobs] += w->phases[i].count;
		if (load > largest)
			largest = load;
	}
	return s->count - largest;
}

static inline uint64_t now_ns(vrx_clock_t clock_ns)
{
#ifdef VRX_BENCH_NO_COMPILER_TIMERS
	(void)clock_ns;
	return 0;
#else
	return clock_ns();
#endif
}

static uint64_t elapsed(vrx_clock_t clock_ns, uint64_t *start)
{
	uint64_t now = now_ns(clock_ns), duration = now - *start;
	*start = now;
	return duration;
}

bool vrx_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode, const vrx_executor_t *executor, vrx_thresholds_t thresholds)
{
	if (!list)
		return false;
	if ((mode != VRX_COMPILE_OPTIMIZED && mode != VRX_COMPILE_REFERENCE) ||
	    !frame || !frame->recording || !frame->recording->generation) {
		vrx_t2cmd_list_clear(list);
		return false;
	}
	vrx_clock_t clock_ns = vrx_registry_clock(frame->recording->resources);
	uint64_t    start    = now_ns(clock_ns);
	vrx_t2cmd_list_clear(list);
	vrx_recording_t *r = frame->recording;
	if (r->graph)
		vrx_logical_clear();
	vrx_gring_allocator_t *ring = r->ring;
	if (!vrx_registry_active(r->resources, ring, r->generation) || !ring->mapped_base)
		return false;
	vrx_upload_plan_t *plan  = ring->uploads;
	bool               draws = false;
	for (size_t i = 0; i < r->limits.workers; ++i)
		draws |= r->workers[i].count != 0;
	vrx_uploads_prepare(plan, draws || r->graph);
	if (!list->workspace)
		list->workspace = calloc(1, sizeof(*list->workspace));
	vrx_workspace_t     *w     = list->workspace;
	vrx_compile_stats_t *stats = &list->stats;
	uint64_t             stage = now_ns(clock_ns);
	vrx_snapshot_t       snapshot;
	vrx_registry_resolve(r->resources, &snapshot);
	const vrx_execution_plan_t *execution = r->plan.plan;
	if (r->graph && !vrx_recording_join_inputs(r, execution ? execution->logical : NULL, execution ? execution->rules : NULL, execution ? execution->max_operands : 0, &snapshot, stats))
		goto fail;
	stats->resolve_ns = elapsed(clock_ns, &stage);
	if (!w || !vrx_schedule_gather(&w->schedule, r, stats))
		goto fail;
	stats->gather_ns = elapsed(clock_ns, &stage);
	jobs_t jobs      = {.workspace = w, .ring = ring, .snapshot = &snapshot};
	bool   shared_indexed;
	if (!validate_all(&jobs, executor, thresholds.validate, &shared_indexed)) {
		if (r->graph) {
			for (uint32_t i = 0; i < jobs.count; i++) {
				const vrx_packet_t *bad = jobs.invalid[i];
				if (!bad)
					continue;
				const vrx_work_t       *op    = r->joined->desc.work + bad->group;
				const vrx_draw_input_t *input = r->joined->payloads[bad->group].render.first;
				while (input->packet != bad)
					input = input->next;
				vrx_logical_fail("invalid geometry or instance range", op, input->mesh.vertices, NULL, input->instances);
				break;
			}
		}
		goto fail;
	}
	stats->validate_ns = elapsed(clock_ns, &stage);
	vrx_schedule_partition(&w->schedule);
	if (r->graph && !vrx_lower_graph_schedule(&w->schedule, r, &snapshot, stats))
		goto fail;
	if (!prepare_phases(w))
		goto fail;
	const vrx_schedule_t *s = &w->schedule;
	stats->peak_bytes += s->phase_count * sizeof(vrx_phase_plan_t);
	stats->partition_ns = elapsed(clock_ns, &stage);
	jobs.ordering       = (vrx_order_inputs_t){
	      .optimized       = mode == VRX_COMPILE_OPTIMIZED,
	      .has_boundaries  = s->has_boundaries,
	      .has_depth       = s->has_depth,
	      .state_batches   = mode == VRX_COMPILE_OPTIMIZED && shared_indexed && s->batchable_layout && !s->has_depth,
	      .multiple_phases = s->phase_count > 1,
    };
	uint32_t work = 0;
	if (s->count >= thresholds.order || s->count >= thresholds.batch)
		work = phase_work(w, executor);
	if (!run(&jobs, executor, work, thresholds.order, s->phase_count, order))
		goto fail;
	stats->sort_ns = elapsed(clock_ns, &stage);
	if (!run(&jobs, executor, work, thresholds.batch, s->phase_count, batch))
		goto fail;
	stats->batch_ns      = elapsed(clock_ns, &stage);
	plan->graph          = r->graph;
	plan->render_count   = s->pass_count;
	stats->render_passes = s->pass_count;
	for (uint32_t i = 0; i < s->pass_count; ++i) {
		stats->attachment_loads += s->passes[i].color.load == VRX_LOAD;
		stats->attachment_stores += s->passes[i].color.store == VRX_STORE;
	}
	if (!vrx_allocate_tables(w, ring, stats))
		goto fail;
	stats->allocate_ns = elapsed(clock_ns, &stage);
	if (plan->used.count > plan->producers.count && !run(&jobs, executor, s->count, thresholds.instances, s->count, instances))
		goto fail;
	stats->instance_ns = elapsed(clock_ns, &stage);
	if (plan->graph)
		vrx_plan_operations(plan, mode);
	if (!vrx_uploads_freeze(plan, mode == VRX_COMPILE_OPTIMIZED) || !vrx_plan_copies(&w->copies, ring, mode))
		goto fail;
	stats->copy_ns     = elapsed(clock_ns, &stage);
	bool parallel_emit = executor && executor->workers >= thresholds.emit_workers && stats->emitted_draws >= thresholds.emit;
	if (!vrx_emit(list, &snapshot, parallel_emit ? executor : NULL))
		goto fail;
	stats->emit_ns      = elapsed(clock_ns, &stage);
	list->ring          = ring;
	list->generation    = ring->generation;
	list->staging_size  = plan->used.staging;
	list->plan_revision = plan->revision;
	/* Emission has counted only entry transfers so far. The last table
	 * claim is dense, even when it merged with a producer in T2. */
	stats->uploads = (vrx_upload_stats_t){
	.reservations   = plan->producers.count,
	.useful_bytes   = plan->producers.useful,
	.entry_bytes    = stats->transferred_bytes - plan->table_bytes,
	.tables         = plan->table_count,
	.table_bytes    = plan->table_bytes,
	.occupied_bytes = vrx_uploads_occupied(plan),
	};
	vrx_gring_get_usage(ring, &stats->requested_copies, &stats->useful_bytes);
	for (uint32_t i = 0; i < plan->operation_count; ++i) {
		const vrx_operation_t *op = plan->operations + i;
		if (op->kind == VRX_WORK_COPY) {
			++stats->requested_copies;
			stats->useful_bytes += op->copy.source.byte_size;
			stats->emitted_copies += op->copy.emitted_bytes != 0;
			stats->transferred_bytes += op->copy.emitted_bytes;
		} else if (op->kind == VRX_WORK_COMPUTE) {
			++stats->dispatches;
			++stats->pipeline_changes;
			unsigned index = vrx_binding_slot(op->dispatch.command.pipeline.id);
			stats->buffer_changes += snapshot.device.compute->reads[index] + snapshot.device.compute->writes[index];
		}
	}
	stats->peak_bytes += vrx_uploads_working_bytes(plan) + list->head + w->copies.count * sizeof(*w->copies.commands);
	stats->compile_ns = now_ns(clock_ns) - start;
	return true;
fail:
	vrx_uploads_rollback(plan);
	vrx_t2cmd_list_clear(list);
	return false;
}

bool vrx_frame_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode)
{
	return vrx_compile(frame, list, mode, NULL, (vrx_thresholds_t){0});
}

bool vrx_frame_compile_parallel(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode, const vrx_executor_t *executor)
{
	if (!executor || !executor->workers || !executor->dispatch) {
		if (list)
			vrx_t2cmd_list_clear(list);
		return false;
	}
	return vrx_compile(frame, list, mode, executor->workers > 1 ? executor : NULL, vrx_parallel_thresholds);
}

/* See the packet and phase sweeps in docs/benchmarks.md. State-run
 * batching is cheaper per packet than even dense ordering. */
const vrx_thresholds_t vrx_parallel_thresholds = {
.validate     = 16384,
.order        = 8192,
.batch        = 49152,
.instances    = 16384,
.emit         = 16384,
.emit_workers = 4,
};
