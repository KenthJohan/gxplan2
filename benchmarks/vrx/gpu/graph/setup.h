#pragma once
#include "compiler/execution.h"
#include "constraints/internal.h"

/* In setup, time projection including lifetime publication. The nested
 * lifetime clock accumulates all root sets. No public graph inspection. */
static struct {
	uint64_t total, expand, project, lifetime;
	unsigned builds, lifetime_passes;
} setup;

extern __typeof__(vrx_expand_plan) __real_vrx_expand_plan;
vrx_logical_t                     *__wrap_vrx_expand_plan(const vrx_logical_desc_t *d, const vrx_root_set_t *sets, uint32_t count)
{
	uint64_t       start = SDL_GetTicksNS();
	vrx_logical_t *l     = __real_vrx_expand_plan(d, sets, count);
	setup.expand         = SDL_GetTicksNS() - start;
	return l;
}

extern __typeof__(vrx_build_render_projections) __real_vrx_build_render_projections;
bool                                            __wrap_vrx_build_render_projections(const vrx_logical_t *l, vrx_choices_t choices,
                                           vrx_graph_output_t output, vrx_projection_t *projections)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_build_render_projections(l, choices, output, projections);
	setup.project  = SDL_GetTicksNS() - start;
	return ok;
}

extern __typeof__(vrx_build_region_lifetimes) __real_vrx_build_region_lifetimes;
bool                                          __wrap_vrx_build_region_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_build_region_lifetimes(g, graph);
	setup.lifetime += SDL_GetTicksNS() - start;
	++setup.lifetime_passes;
	return ok;
}

extern __typeof__(vrx_plan_compile) __real_vrx_plan_compile;
vrx_execution_plan_t               *__wrap_vrx_plan_compile(const vrx_graph_definition_t *d)
{
	++setup.builds;
	assert(setup.builds == 1);
#ifdef VRX_SPACE
	tracing = true;
#endif
	uint64_t              start = SDL_GetTicksNS();
	vrx_execution_plan_t *p     = __real_vrx_plan_compile(d);
	setup.total                 = SDL_GetTicksNS() - start;
	assert(p && setup.lifetime_passes == d->choice_count);
#ifdef VRX_SPACE
	tracing = false;
	space_report(true);
#endif
	return p;
}

extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	assert(!intervals.bind);
#ifdef VRX_SPACE
	tracing = true;
#endif
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_instantiate(r, snapshot);
	intervals.bind = SDL_GetTicksNS() - start;
#ifdef VRX_SPACE
	tracing = false;
#endif
	return ok;
}
