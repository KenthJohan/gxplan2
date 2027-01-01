/* Untimed. Count allocation calls in the linked renderer across one peak,
 * including temporary graph analysis. Only the eight reusable arrays in
 * these workloads contribute to occupied and retained bytes. */
#include "test_gpu.h"
#include "plan_inputs.h"
#include "backend/internal.h"
#include "compiler/plan.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static unsigned allocations, resizes;
void           *__real_malloc(size_t);
void           *__real_calloc(size_t, size_t);
void           *__real_realloc(void *, size_t);

void *__wrap_malloc(size_t bytes)
{
	++allocations;
	return __real_malloc(bytes);
}

void *__wrap_calloc(size_t n, size_t bytes)
{
	++allocations;
	return __real_calloc(n, bytes);
}

void *__wrap_realloc(void *old, size_t bytes)
{
	++allocations;
	++resizes;
	return __real_realloc(old, bytes);
}

static vrx_execution_plan_t *definition(void)
{
	const vrx_version_t       v[]    = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 6, VRX_IMPORTED_INITIALIZED),
	         plan_buffer(3, 3, 64, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED)};
	const vrx_plan_buffer_t   b[]    = {{1, {0, 8, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {1, 64, 64}, 0}};
	const vrx_access_t        a[]    = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(2, VRX_ACCESS_INDEX), plan_read(3, VRX_ACCESS_STORAGE)};
	const vrx_attachment_t    color  = plan_color(0, 4);
	const vrx_render_group_t  render = {.attachments = &color, .attachment_count = 1};
	const vrx_work_t          work   = {.id = 5, .render = &render, .accesses = a, .access_count = 3};
	const vrx_logical_phase_t phase  = {1, VRX_PHASE_STRICT, &work.id, 1};
	const vrx_logical_pass_t  pass   = {1, &phase, 1};
	const vrx_root_t          root   = {VRX_ROOT_PRESENT, 4};
	const vrx_root_set_t      set    = {&root, 1};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 4, .buffers = b, .buffer_count = 3, .work = &work, .work_count = 1, .passes = &pass, .pass_count = 1, .choices = &set, .choice_count = 1});
}

static void record(vrx_backend_t *b, vrx_encoder_t e, vrx_geometry_t mesh, bool graph, unsigned draws)
{
	vrx_allocation_t input = {VRX_ALLOC_INSTANCE, 1, {1, 64, 64}};
	if (graph) {
		assert(vrx_graph_mesh(e, (vrx_mesh_t){1, 2}, &mesh));
		void *m = vrx_graph_alloc(e, 3, &input);
		assert(m);
		memset(m, 0, 64);
		for (unsigned i = 0; i < draws; i += 2) {
			assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 5, .bindings.sequence = i, .mesh = {1, 2}, .instances = 3}));
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 5, .bindings = {.slots.pipeline = TEST_ARRAY_PIPELINE, .sequence = i + 1}, .vertices = 1}));
		}
	} else {
		vrx_gring_slice_t m;
		assert(vrx_gring_alloc(&b->ring, &input, &m));
		memset(m.cpu_ptr, 0, 64);
		vrx_gcmd_indexed_t indexed = {mesh, m.destination, 1, 0, m.instance_owner};
		vrx_gcmd_array_t   array   = {.geometry = {.vertices = mesh.vertices, .vertex_stride = 8, .count = 3}, .instance_count = 1};
		for (unsigned i = 0; i < draws; i += 2) {
			assert(vrx_encoder_indexed(e, (vrx_draw_t){.sequence = i}, &indexed));
			assert(vrx_encoder_array(e, (vrx_draw_t){.sequence = i + 1, .pipeline = TEST_ARRAY_PIPELINE}, &array));
		}
	}
}

static void measure(bool graph, bool reuse, vrx_compile_mode_t mode)
{
	enum { PEAK = 10000 };
	const unsigned counts[] = {2, 2, PEAK, PEAK, 2, 0, PEAK};
	vrx_backend_t  b;
	test_backend_init(&b, 128 * 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, PEAK, PEAK * sizeof(vrx_gcmd_array_t)}));
	vrx_t2cmd_list_t      list   = {0};
	vrx_texture_view_t    target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_geometry_t        mesh   = {.vertices = {test_buffer(&b, VRX_BUFFER_VERTEX, 24), 0, 24}, .vertex_stride = 8, .indices = {test_buffer(&b, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3};
	vrx_execution_plan_t *plan   = reuse ? definition() : NULL;
	assert(!reuse || plan);
	for (unsigned i = 0; i < SDL_arraysize(counts); ++i) {
		allocations = resizes = 0;
		assert(vrx_backend_begin(&b));
		if (reuse)
			assert(vrx_frame_begin_plan(&f, b.resources, &b.ring, plan, 0, target));
		else if (graph)
			assert(vrx_frame_begin_graph(&f, b.resources, &b.ring, target));
		else
			assert(vrx_frame_begin(&f, b.resources, &b.ring, &test_desc));
		unsigned      begin = allocations;
		vrx_encoder_t e     = vrx_frame_encoder(&f, 0);
		if (graph && !reuse) {
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 5, .color = {.output = 4, .clear = {0, 0, 1, 1}}}));
			assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 4));
		}
		record(&b, e, mesh, graph, counts[i]);
		assert(allocations == begin);
		assert(vrx_frame_compile(&f, &list, mode, NULL) && list.stats.emitted_draws == counts[i]);
		unsigned              total = allocations, growth = resizes;
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&b, &list, &checked));
		const vrx_workspace_t   *w = list.workspace;
		const vrx_upload_plan_t *p = b.ring.uploads;
		const vrx_recording_t   *r = f.recording;
		assert(w->schedule.phase_count == 1);
		size_t used = 0, retained = 0;
#define COUNT(array, count, capacity)              \
	do {                                           \
		used += (count) * sizeof(*(array));        \
		retained += (capacity) * sizeof(*(array)); \
	} while (0)
		COUNT(r->phases, graph ? 0 : r->group_count, r->phase_capacity);
		COUNT(w->schedule.offsets, r->group_count + 1, w->schedule.phase_capacity);
		COUNT(w->phases->batches, w->phases->used, w->phases->capacity);
		COUNT(w->copies.commands, w->copies.count, w->copies.capacity);
		COUNT(p->selections, p->selection_count, p->selection_capacity);
		COUNT(p->draws, p->draw_count, p->draw_capacity);
		COUNT(p->models, p->model_count, p->model_capacity);
		COUNT(p->operations, p->operation_count, p->operation_capacity);
#undef COUNT
		printf("%s,%u,%u,%u,%u,%u,%u,%zu,%zu,%" PRIu64 ",%zu\n", reuse ? "plan" : graph ? "fresh" :
		                                                                                  "explicit",
		mode, i, counts[i], begin, total, growth, used, retained, list.stats.peak_bytes, list.head);
		assert(vrx_backend_cancel(&b));
	}
	if (plan)
		vrx_plan_release(plan);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	puts("path,mode,frame,draws,begin_allocations,total_allocations,reallocations,occupied_B,retained_B,compiler_peak_B,t2_B");
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		measure(false, false, mode);
		measure(true, false, mode);
		measure(true, true, mode);
	}
}
