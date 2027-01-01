#pragma once
/* GNU link probes, used only in the paired recording builds. */
#include "compiler/plan.h"
#include "constraints/projection.h"
#ifndef VRX_CONTROL
#include "recording/declarations.h"
#endif
#include <time.h>

typedef struct {
	uint64_t record, expand, schedule, validation, bind;
} intervals_t;
static intervals_t intervals;

#ifdef VRX_SPACE
#include "space.h"
#endif
#ifdef VRX_REUSE
#include "setup.h"
#endif

extern __typeof__(vrx_backend_begin) __real_vrx_backend_begin;
bool                                 __wrap_vrx_backend_begin(vrx_backend_t *b)
{
	bool ok   = __real_vrx_backend_begin(b);
	intervals = (intervals_t){.record = SDL_GetTicksNS()};
	return ok;
}

extern __typeof__(vrx_frame_compile) __real_vrx_frame_compile;
bool                                 __wrap_vrx_frame_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode, const vrx_executor_t *executor)
{
	intervals.record = SDL_GetTicksNS() - intervals.record;
	return __real_vrx_frame_compile(frame, list, mode, executor);
}

#ifdef VRX_CONTROL
extern __typeof__(vrx_logical_build) __real_vrx_logical_build;
vrx_logical_t                       *__wrap_vrx_logical_build(const vrx_logical_desc_t *d)
#else
extern __typeof__(vrx_expand_recording) __real_vrx_expand_recording;
vrx_logical_t                          *__wrap_vrx_expand_recording(const vrx_joined_t *d)
#endif
{
#ifdef VRX_SPACE
	tracing = true;
#endif
	uint64_t start = SDL_GetTicksNS();
#ifdef VRX_CONTROL
	vrx_logical_t *l = __real_vrx_logical_build(d);
#else
	vrx_logical_t *l = __real_vrx_expand_recording(d);
#endif
	intervals.expand = SDL_GetTicksNS() - start;
#ifdef VRX_SPACE
	tracing = false;
#endif
	return l;
}

extern __typeof__(vrx_build_compact_schedule) __real_vrx_build_compact_schedule;
vrx_execution_t                              *__wrap_vrx_build_compact_schedule(const vrx_logical_t *l)
{
#ifdef VRX_SPACE
	tracing = true;
#endif
	uint64_t         start = SDL_GetTicksNS();
	vrx_execution_t *g     = __real_vrx_build_compact_schedule(l);
	intervals.schedule     = SDL_GetTicksNS() - start;
#ifdef VRX_SPACE
	tracing = false;
#endif
	return g;
}

extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
const char                              *__wrap_vrx_validate_commands(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, vrx_validated_frame_t *frame)
{
	uint64_t    start    = SDL_GetTicksNS();
	const char *error    = __real_vrx_validate_commands(b, list, frame);
	intervals.validation = SDL_GetTicksNS() - start;
	return error;
}

static size_t retained(const vrx_renderer_t *renderer)
{
	const vrx_t2cmd_list_t  *list  = &renderer->commands;
	const vrx_upload_plan_t *p     = list->ring->uploads;
	const vrx_workspace_t   *w     = list->workspace;
	const vrx_schedule_t    *s     = &w->schedule;
	const vrx_recording_t   *f     = renderer->frame.recording;
	size_t                   bytes = list->capacity + sizeof(*w) + w->capacity * sizeof(*w->phases) + w->copies.capacity * sizeof(*w->copies.commands) +
	               2 * s->capacity * sizeof(vrx_entry_t) + s->phase_capacity * sizeof(uint32_t) +
	               s->graph_capacity * (sizeof(vrx_pass_t) + sizeof(vrx_phase_desc_t)) +
	               f->phase_capacity * sizeof(vrx_phase_desc_t) + p->operation_capacity * sizeof(vrx_operation_t) + p->selection_capacity * sizeof(vrx_selection_t);
	for (unsigned i = 0; i < w->capacity; i++)
		bytes += w->phases[i].capacity * sizeof(vrx_batch_t);
#ifdef VRX_CONTROL
	return bytes + f->work_capacity * sizeof(vrx_name_t);
#elif defined(VRX_7I)
	return bytes + vrx_graph_capacity(f);
#else
	return bytes + vrx_graph_capacity(f) + vrx_frozen_draw_capacity_bytes(p);
#endif
}

static void window_stats(vrx_renderer_t *renderer, uint64_t elapsed, uint64_t cpu)
{
#ifdef VRX_SPACE
	space_report(false);
#endif
#ifdef VRX_REUSE
	printf("build_ns=%" PRIu64 " build_expand_ns=%" PRIu64 " project_ns=%" PRIu64 " lifetime_ns=%" PRIu64 " builds=%u schedules=%u ",
	setup.total, setup.expand, setup.project, setup.lifetime, setup.builds, setup.lifetime_passes);
#endif
	printf("elapsed_ns=%" PRIu64 " process_ns=%" PRIu64 " retained_B=%zu\n", elapsed, cpu, retained(renderer));
}

typedef struct {
	vrx_renderer_stats_t stats;
	intervals_t          time;
	uint64_t             extract;
} timed_frame_t;

static void report(const timed_frame_t *sample, unsigned index)
{
	const vrx_compile_stats_t *a = &sample->stats.compile;
	assert(sample->stats.outcome == VRX_FRAME_SUBMITTED && a->useful_bytes == a->transferred_bytes);
	intervals_t t = sample->time;
	printf("bind_ns=%" PRIu64 " gather_ns=%" PRIu64 " partition_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64
	       " allocate_ns=%" PRIu64 " instance_ns=%" PRIu64 " copy_ns=%" PRIu64 " emit_ns=%" PRIu64 " ",
	t.bind, a->gather_ns, a->partition_ns, a->sort_ns, a->batch_ns, a->allocate_ns, a->instance_ns, a->copy_ns, a->emit_ns);
	printf("frame=%u extract_ns=%" PRIu64 " record_ns=%" PRIu64 " resolve_ns=%" PRIu64 " expand_ns=%" PRIu64 " schedule_ns=%" PRIu64
	       " validate_ns=%" PRIu64 " compile_ns=%" PRIu64 " validation_ns=%" PRIu64 " frame_ns=%" PRIu64
	       " inputs=%u draws=%u dispatches=%u instances=%" PRIu64 " copies=%u transfer_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu peak_B=%" PRIu64 "\n",
	index + 1, sample->extract, t.record - sample->extract, a->resolve_ns, t.expand, t.schedule, a->validate_ns, a->compile_ns, t.validation, sample->stats.cpu_frame_ns,
	a->input_draws, a->emitted_draws, a->dispatches, a->instances, a->emitted_copies, a->transferred_bytes, a->t1_bytes, sample->stats.command_bytes, a->peak_bytes);
}
