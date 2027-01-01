#include "plan_inputs.h"
#include "test_gpu.h"
#include "../src/rendering/backend/internal.h"
#include <string.h>

/* Compare T2 on consecutive generations with an independently rebuilt list.
 * Depth, visibility and the camera depend on the view, never on a row. */
static void view(vrx_backend_t *b, vrx_frame_t *frame, vrx_execution_plan_t *plan,
const vrx_element_table_t *t, const vrx_element_handle_t *handles, const vrx_element_desc_t *reference,
vrx_buffer_handle_t mesh, unsigned camera)
{
	vrx_t2cmd_list_t   lists[2] = {0};
	vrx_texture_view_t target   = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	for (unsigned path = 0; path < 2; path++) {
		assert(vrx_backend_begin(b));
		assert(vrx_frame_begin_plan(frame, b->resources, &b->ring, plan, 0, target));
		vrx_encoder_t e = vrx_frame_encoder(frame, 0);
		assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = mesh, .count = 6, .stride = 4, .origin = VRX_IMPORTED_INITIALIZED}));
		assert(vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){mesh, 24, 12}, VRX_IMPORTED_INITIALIZED));
		for (unsigned n = 0; n < 3; n++) {
			unsigned i = camera ? 2 - n : n;
			if (i == camera)
				continue;
			const vrx_element_desc_t *d = path ? vrx_element_get(t, handles[i]) : reference + i;
			assert(d);
			vrx_graph_array_t draw = {.id = 9, .vertices = 1, .vertex_range = {d->geometry - 1, 3}, .model = VRX_IDENTITY_MATRIX, .bindings = {.sequence = i, .depth = camera ? i : 3 - i, .slots = {d->pipeline - 1, d->material - 1}}};
			draw.model[12]         = (float)i - camera;
			assert(vrx_graph_draw_array(e, &draw));
		}
		assert(vrx_frame_compile(frame, lists + path, VRX_COMPILE_OPTIMIZED, NULL));
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(b, lists + path, &checked));
		assert(vrx_backend_cancel(b));
	}
	assert(lists[0].head == lists[1].head && !memcmp(lists[0].buffer, lists[1].buffer, lists[0].head));
	for (unsigned i = 0; i < 2; ++i)
		vrx_t2cmd_list_fini(lists + i);
}

int main(void)
{
	vrx_element_table_t *t = vrx_elements_create(130);
	vrx_element_desc_t   d = {1, 1, TEST_ARRAY_PIPELINE + 1, {0}};
	assert(t && !vrx_elements_retain(t) && !vrx_elements_edit(t));
	unsigned             slots[] = {63, 64, 129, 61, 62, 65};
	vrx_element_handle_t h[6];
	vrx_element_desc_t   original[6];
	for (unsigned i = 0; i < 6; i++) {
		original[i] = d;
		h[i]        = vrx_element_insert(t, slots[i], d);
		assert(h[i].generation && !vrx_element_insert(t, slots[i], d).generation);
	}
	assert(!vrx_element_insert(t, 130, d).generation && !vrx_element_insert(t, 0, (vrx_element_desc_t){0}).generation);
	assert(vrx_elements_publish(t) && !vrx_elements_publish(t));
	assert(!vrx_element_remove(t, h[0]) && !vrx_element_update(t, h[1], d));
	vrx_elements_t run = vrx_elements_changed(t, 0);
	assert(run.first == 61 && run.count == 5);
	run = vrx_elements_changed(t, 66);
	assert(run.first == 129 && run.count == 1 && !vrx_elements_changed(t, 130).count);
	assert(vrx_elements_retain(t) && vrx_elements_retain(t));
	vrx_element_table_t *edit = vrx_elements_edit(t);
	assert(edit && vrx_element_remove(edit, h[2]));
	vrx_element_handle_t cancelled = vrx_element_insert(edit, 129, d);
	assert(cancelled.generation);
	vrx_elements_release(edit);
	edit = vrx_elements_edit(t);
	assert(!vrx_elements_changed(edit, 0).count);
	for (unsigned i = 0; i < 4; i++) {
		vrx_element_desc_t modified = d;
		switch (i) {
		case 0:
			modified.geometry = 3;
			break;
		case 1:
			modified.material = 5;
			break;
		case 2:
			modified.pipeline = 2;
			break;
		case 3:
			modified.layout = (vrx_layout_t){8, 16, 4};
			break;
		}
		assert(vrx_element_update(edit, h[i], modified));
	}
	assert(vrx_element_remove(edit, h[4]) && !vrx_element_remove(edit, h[4]));
	vrx_element_handle_t next = vrx_element_insert(edit, 62, d);
	assert(next.generation && next.generation != h[4].generation && !vrx_element_update(edit, h[4], d));
	assert(vrx_element_remove(edit, h[5]) && vrx_elements_publish(edit));
	assert(vrx_element_get(edit, h[0])->geometry == 3 && vrx_element_get(edit, h[1])->material == 5);
	assert(vrx_element_get(edit, h[2])->pipeline == 2 && vrx_element_get(edit, h[3])->layout.id == 8);
	assert(!vrx_element_get(edit, h[4]) && !vrx_element_get(edit, h[5]) && vrx_element_get(edit, next));
	assert(!vrx_element_get(edit, cancelled) && !vrx_element_get(t, next));
	assert(vrx_elements_changed(edit, 61).count == 5);
	vrx_elements_release(t);
	vrx_backend_t backend;
	test_backend_init(&backend, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 4, 1024}));
	vrx_buffer_handle_t   mesh = test_buffer(&backend, VRX_BUFFER_VERTEX, 64);
	vrx_execution_plan_t *plan = plan_boundary(true);
	assert(plan);
	for (unsigned camera = 0; camera < 2; camera++) {
		for (unsigned i = 0; i < 6; i++)
			assert(vrx_element_get(t, h[i])->material == 1 && vrx_element_get(t, h[i])->geometry == 1);
		view(&backend, &f, plan, t, h, original, mesh, camera);
		vrx_elements_release(t);
	}
	vrx_plan_release(plan);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&backend));
	vrx_elements_release(edit);
}
