#include "plan_inputs.h"
#include "test_gpu.h"
#include "../src/rendering/backend/internal.h"
#include "../src/rendering/compiler/execution.h"
#include "../src/rendering/constraints/internal.h"
#include <string.h>

/* Observe the real setup and frame paths independently. A stable revision
 * alone cannot exclude a second dependency pass or a rescheduled choice. */
static struct {
	unsigned plans, projection_calls, declarations;
	unsigned root_sets, hazards, lifetimes, instantiations;
} calls;
static bool fail_last, fail_compact;

extern __typeof__(vrx_plan_compile) __real_vrx_plan_compile;
vrx_execution_plan_t               *__wrap_vrx_plan_compile(const vrx_graph_definition_t *d)
{
	++calls.plans;
	return __real_vrx_plan_compile(d);
}

extern __typeof__(vrx_build_render_projections) __real_vrx_build_render_projections;
bool                                            __wrap_vrx_build_render_projections(const vrx_logical_t *logical, vrx_choices_t choices,
                                           vrx_graph_output_t output, vrx_projection_t *projections)
{
	assert(output == VRX_PLAN && choices.count == 2);
	++calls.projection_calls;
	return __real_vrx_build_render_projections(logical, choices, output, projections);
}

extern __typeof__(vrx_declare_render_dependencies) __real_vrx_declare_render_dependencies;
bool                                               __wrap_vrx_declare_render_dependencies(vrx_analysis_t *g, vrx_choices_t choices)
{
	++calls.declarations;
	return __real_vrx_declare_render_dependencies(g, choices);
}

extern __typeof__(vrx_seed_render_roots) __real_vrx_seed_render_roots;
bool                                     __wrap_vrx_seed_render_roots(vrx_analysis_t *g, size_t choice)
{
	assert(choice == calls.root_sets % 2);
	++calls.root_sets;
	return __real_vrx_seed_render_roots(g, choice);
}

extern __typeof__(vrx_resolve_storage_hazards) __real_vrx_resolve_storage_hazards;
bool                                           __wrap_vrx_resolve_storage_hazards(vrx_analysis_t *g, uint32_t count)
{
	assert(g->choice == calls.hazards % 2);
	++calls.hazards;
	return __real_vrx_resolve_storage_hazards(g, count);
}

/* Fail the second compact allocation after its public graph is complete.
 * Both that graph and the first pair must be released on this path. */
extern __typeof__(vrx_build_region_lifetimes) __real_vrx_build_region_lifetimes;
bool                                          __wrap_vrx_build_region_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph)
{
	assert(g->choice == calls.lifetimes % 2);
	++calls.lifetimes;
	bool ok = __real_vrx_build_region_lifetimes(g, graph);
	if (fail_last && g->choice == 1) {
		assert(ok && graph->live_count == 1);
		fail_compact = true;
	}
	return ok;
}

extern __typeof__(malloc) __real_malloc;
void                     *__wrap_malloc(size_t size)
{
	if (fail_compact) {
		assert(size == sizeof(vrx_execution_t) + sizeof(vrx_step_t));
		fail_compact = false;
		return NULL;
	}
	return __real_malloc(size);
}

extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	++calls.instantiations;
	return __real_vrx_instantiate(r, snapshot);
}

static void check_counts(unsigned builds, unsigned frames)
{
	assert(calls.plans == builds && calls.projection_calls == builds && calls.declarations == builds);
	assert(calls.root_sets == 2 * builds && calls.hazards == calls.root_sets && calls.lifetimes == calls.root_sets);
	assert(calls.instantiations == frames);
}

static void reuse(vrx_compile_mode_t mode)
{
	enum { PEAK = 10000 };
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, PEAK, PEAK * sizeof(vrx_gcmd_array_t)}));
	vrx_t2cmd_list_t    list   = {0};
	vrx_texture_view_t  target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_buffer_handle_t mesh   = test_buffer(&b, VRX_BUFFER_VERTEX, 36);
	memset(&calls, 0, sizeof(calls));

	vrx_execution_plan_t *plan = plan_boundary(false);
	assert(plan);
	check_counts(1, 0);
	fail_last = true;
	assert(!vrx_plan_compile(vrx_plan_definition(plan)));
	assert(!fail_compact && !strcmp(vrx_logical_error(), "graph allocation failed"));
	fail_last = false;
	check_counts(2, 0);
	enum { NORMAL,
		GROW_BUFFER,
		REJECT,
		REPLACE };
	const struct {
		unsigned draws, instances, vertices, action;
	} frames[] = {
	{0, 1, 3, NORMAL}, {1, 1, 3, NORMAL}, {100, 1, 3, NORMAL}, {PEAK, 1, 3, NORMAL}, {PEAK, 5, 3, NORMAL},
	{2, 5, 3, GROW_BUFFER}, {0, 1, 3, NORMAL}, {PEAK, 1, 3, NORMAL}, {PEAK, 3, 3, NORMAL},
	{1, 1, 4, REJECT}, /* New read across the copy must fail on the original plan. */
	{1, 1, 3, NORMAL}, /* Original revision still works. */
	{1, 1, 4, REPLACE}, {PEAK, 2, 4, NORMAL}};
	unsigned offset = 0, builds = 1;
	uint64_t revision = 0;
	for (unsigned j = 0; j < SDL_arraysize(frames); ++j) {
		if (frames[j].action == GROW_BUFFER) {
			assert(vrx_buffer_release(b.resources, mesh));
			mesh   = test_buffer(&b, VRX_BUFFER_VERTEX, 128);
			offset = 16;
		}
		if (frames[j].action == REPLACE) {
			vrx_execution_plan_t *next = plan_boundary(true);
			assert(next && next->revision != revision);
			vrx_plan_release(plan);
			plan = next;
			++builds;
		}
		check_counts(builds + 1, j);
		assert(vrx_backend_begin(&b) && vrx_frame_begin_plan(&f, b.resources, &b.ring, plan, 0, target));
		const vrx_plan_frame_t *view = &f.recording->plan;
		if (!j || frames[j].action == REPLACE)
			revision = view->revision;
		const vrx_graph_t *graph = view->schedule->graph;
		assert(view->revision == revision && graph->live_count == 2);
		assert(graph->dependency_count == builds - 1);
		if (builds == 2) {
			vrx_dependency_t dep = graph->dependencies[0];
			assert(dep.before == 9 && dep.after == 1 && dep.reasons == VRX_DEP_WAR);
		}
		vrx_encoder_t e = vrx_frame_encoder(&f, 0);
		assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = mesh, .offset = offset, .count = 6, .stride = 4, .origin = VRX_IMPORTED_INITIALIZED}));
		assert(vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){mesh, offset + 24, 12}, VRX_IMPORTED_INITIALIZED));
		for (unsigned i = 0; i < frames[j].draws; i++)
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 9, .bindings = {.slots.pipeline = TEST_ARRAY_PIPELINE, .sequence = i}, .vertices = 1, .vertex_range.count = frames[j].vertices, .instance_count = frames[j].instances}));
		bool ok = vrx_frame_compile(&f, &list, mode, NULL);
		if (frames[j].action == REJECT) {
			assert(!ok && gpu.mapped && !list.head && strstr(vrx_logical_error(), "undeclared plan draw read"));
		} else {
			assert(ok && list.stats.input_draws == frames[j].draws && list.stats.emitted_draws == frames[j].draws);
			assert(list.stats.instances == frames[j].draws * frames[j].instances);
			assert(b.ring.uploads->operations[builds - 1].kind == VRX_WORK_COPY);
			vrx_validated_frame_t checked;
			assert(!vrx_validate_commands(&b, &list, &checked));
		}
		assert(vrx_backend_cancel(&b));
		check_counts(builds + 1, j + 1);
	}
	vrx_plan_release(plan);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	reuse(VRX_COMPILE_OPTIMIZED);
	reuse(VRX_COMPILE_REFERENCE);
}
