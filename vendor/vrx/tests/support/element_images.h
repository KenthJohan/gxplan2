#pragma once
#include "transient_images.h"

/* Reuse the ID shader and a single exported target. Keep the two readers
 * of the older revision alive while the writer reuses a destination. */
static vrx_execution_plan_t *element_plan(void)
{
	vrx_version_t       v[]      = {plan_buffer(1, 1, 72, VRX_IMPORTED_INITIALIZED), plan_image(2, 2, VRX_IMPORTED_INITIALIZED),
	           plan_image(3, 3, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED)};
	vrx_plan_buffer_t   vertices = {1, {0, 8, 4}, 0};
	vrx_access_t        uses[]   = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(2, VRX_ACCESS_SAMPLED), plan_read(3, VRX_ACCESS_SAMPLED)};
	vrx_attachment_t    color    = plan_color(0, 4);
	vrx_render_group_t  render   = {.attachments = &color, .attachment_count = 1};
	vrx_work_t          work     = {.id = 1, .render = &render, .accesses = uses, .access_count = 3};
	vrx_logical_phase_t phase    = {1, VRX_PHASE_BACK_TO_FRONT, &work.id, 1};
	vrx_logical_pass_t  pass     = {1, &phase, 1};
	vrx_root_t          output   = {VRX_ROOT_READBACK, 4};
	vrx_root_set_t      roots    = {&output, 1};
	vrx_transient_t     target   = {.slot = 4, .width = SIDE, .height = SIDE};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 4, .work = &work, .work_count = 1, .buffers = &vertices, .buffer_count = 1, .passes = &pass, .pass_count = 1, .choices = &roots, .choice_count = 1, .transients = &target, .transient_count = 1});
}

static void element_images(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
vrx_material_handle_t plain, vrx_material_handle_t alternate, vrx_pipeline_handle_t pipeline)
{
	vrx_execution_plan_t *plan = element_plan();
	vrx_element_table_t  *old  = vrx_elements_create(3);
	vrx_element_handle_t  h[3], new_handle;
	vrx_material_views_t  pair;
	assert(plan && old && vrx_renderer_material_views(r, alternate, &pair));
	for (unsigned i = 0; i < 3; i++) {
		h[i] = vrx_element_insert(old, i, (vrx_element_desc_t){i + 1, plain.id, pipeline.id, {0}});
		assert(h[i].generation);
	}
	assert(vrx_elements_publish(old) && vrx_elements_retain(old) && vrx_elements_retain(old));
	vrx_element_table_t *current = vrx_elements_edit(old);
	assert(current && vrx_element_remove(current, h[0]));
	new_handle = vrx_element_insert(current, 0, (vrx_element_desc_t){3, alternate.id, pipeline.id, {0}});
	assert(new_handle.generation && vrx_element_update(current, h[2], (vrx_element_desc_t){1, plain.id, pipeline.id, {0}}));
	assert(vrx_elements_publish(current) && !vrx_element_get(current, h[0]));
	vrx_elements_release(old);

	uint8_t      reference[3][BYTES], pixels[BYTES];
	vrx_output_t keys[3] = {0};
	for (unsigned persistent = 0; persistent < 2; persistent++) {
		for (unsigned frame = 0; frame < 3; frame++) {
			unsigned             camera      = frame % 2;
			bool                 replacement = frame == 2;
			vrx_element_table_t *view        = replacement ? current : old;
			vrx_encoder_t        e           = vrx_plan_begin(r, plan, 0, (vrx_texture_view_t){0});
			assert(e.worker && !vrx_transient_output(keys[frame]));
			if (persistent)
				for (unsigned j = frame + 1; j < 3; j++)
					assert(vrx_transient_output(keys[j]));
			assert(vrx_graph_texture(e, 2, pair.views[0]) && vrx_graph_texture(e, 3, pair.views[1]));
			float *v = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 9, {0, 8, 4}});
			assert(v);
			for (unsigned row = 0; row < 3; row++)
				memcpy(v + row * 6, (float[]){0, row, 1, row, 2, row}, 24);
			for (unsigned n = 0; n < 3; n++) {
				unsigned i = persistent ? 2 - n : n;
				if (i == camera + 1)
					continue;
				unsigned                  row     = replacement ? 2 - i : i;
				vrx_material_handle_t     mat     = replacement && !i ? alternate : plain;
				vrx_element_desc_t        rebuilt = {row + 1, mat.id, pipeline.id, {0}};
				const vrx_element_desc_t *d       = persistent ? vrx_element_get(view, replacement && !i ? new_handle : h[i]) : &rebuilt;
				assert(d);
				vrx_version_id_t  samples[] = {2, d->material == alternate.id ? 3u : 2u};
				vrx_graph_array_t draw      = {.id = 1, .vertices = 1, .vertex_range = {3 * (d->geometry - 1), 3}, .instance_count = camera + 1, .bindings = {.sequence = i, .depth = camera ? 2 - i : i, .pipeline = {d->pipeline}, .material = {d->material}, .samples = samples, .sample_count = 2}, .model = {[0] = camera + 1, [5] = 1}};
				assert(vrx_graph_draw_array(e, &draw));
			}
			keys[frame] = vrx_plan_output(e, 4);
			if (persistent)
				vrx_elements_release(view);
			assert(vrx_renderer_end(r) && vrx_transient_output(keys[frame]));
		}
		for (unsigned j = 0; j < 3; j++) {
			read_color(device, download, keys[j], pixels);
			if (persistent)
				assert(!memcmp(pixels, reference[j], BYTES));
			else
				memcpy(reference[j], pixels, BYTES);
		}
	}
	assert(memcmp(reference[0], reference[1], BYTES) && memcmp(reference[0], reference[2], BYTES));
	vrx_encoder_t e         = vrx_plan_begin(r, plan, 0, (vrx_texture_view_t){0});
	vrx_output_t  cancelled = vrx_plan_output(e, 4);
	assert(e.worker && vrx_graph_cancel(e) && !vrx_transient_output(cancelled));
	assert(!vrx_transient_output(keys[0]) && vrx_transient_output(keys[1]) && vrx_transient_output(keys[2]));
	vrx_plan_release(plan);
}
