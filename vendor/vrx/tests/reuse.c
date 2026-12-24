#include "plan_inputs.h"
#include "test_gpu.h"
#include "../src/backend/internal.h"
#include "../src/compiler/execution.h"
#include "../src/graph/internal.h"
#include <string.h>

/* Observe the real setup and frame paths independently. A stable revision
 * alone cannot exclude a second dependency pass or a rescheduled choice. */
static unsigned definitions, dependencies, schedules, instances;

extern __typeof__(vrx_plan_compile) __real_vrx_plan_compile;
vrx_execution_plan_t               *__wrap_vrx_plan_compile(const vrx_graph_definition_t *d)
{
	++definitions;
	return __real_vrx_plan_compile(d);
}

extern __typeof__(vrx_graph_dependencies) __real_vrx_graph_dependencies;
bool                                      __wrap_vrx_graph_dependencies(vrx_analysis_t *g, const vrx_root_set_t *choices, uint32_t count)
{
	++dependencies;
	return __real_vrx_graph_dependencies(g, choices, count);
}

extern __typeof__(vrx_graph_select) __real_vrx_graph_select;
bool                                __wrap_vrx_graph_select(vrx_analysis_t *g)
{
	++schedules;
	return __real_vrx_graph_select(g);
}

extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	++instances;
	return __real_vrx_instantiate(r, snapshot);
}

static void counts(unsigned builds, unsigned frames)
{
	assert(definitions == builds && dependencies == builds);
	assert(schedules == 2 * builds && instances == frames);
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
	definitions = dependencies = schedules = instances = 0;

	vrx_execution_plan_t *plan = plan_boundary(false);
	assert(plan);
	counts(1, 0);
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
		counts(builds, j);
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
		bool ok = vrx_frame_compile(&f, &list, mode);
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
		counts(builds, j + 1);
	}
	vrx_plan_release(plan);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	reuse(VRX_COMPILE_OPTIMIZED);
	reuse(VRX_COMPILE_REFERENCE);
}
