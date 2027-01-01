#pragma once
#include "transient_images.h"

/* Reuse the ID shader and a single exported target. Keep the two readers
 * of the older revision alive while the writer reuses a destination. */
static vrx_execution_plan_t *element_plan(vrx_layout_t layout)
{
	vrx_version_t       v[]     = {plan_buffer(1, 1, 72, VRX_IMPORTED_INITIALIZED), plan_image(2, 2, VRX_IMPORTED_INITIALIZED),
	          plan_image(3, 3, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED), plan_buffer(5, 5, 6, VRX_IMPORTED_INITIALIZED), plan_buffer(6, 6, 96, VRX_IMPORTED_INITIALIZED)};
	vrx_plan_buffer_t   rules[] = {{1, {0, 8, 4}, 0}, {5, {0, 2, 2}, 0}, {6, layout, 0}};
	vrx_access_t        uses[]  = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(2, VRX_ACCESS_SAMPLED), plan_read(3, VRX_ACCESS_SAMPLED), plan_read(5, VRX_ACCESS_INDEX), plan_read(6, VRX_ACCESS_STORAGE)};
	vrx_attachment_t    color   = plan_color(0, 4);
	vrx_render_group_t  render  = {.attachments = &color, .attachment_count = 1};
	vrx_work_t          work    = {.id = 1, .render = &render, .accesses = uses, .access_count = layout.id ? 5 : 3};
	vrx_logical_phase_t phase   = {1, VRX_PHASE_BACK_TO_FRONT, &work.id, 1};
	vrx_logical_pass_t  pass    = {1, &phase, 1};
	vrx_root_t          output  = {VRX_ROOT_READBACK, 4};
	vrx_root_set_t      roots   = {&output, 1};
	vrx_transient_t     target  = {.slot = 4, .width = SIDE, .height = SIDE};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = layout.id ? 6 : 4, .work = &work, .work_count = 1, .buffers = rules, .buffer_count = layout.id ? 3 : 1, .passes = &pass, .pass_count = 1, .choices = &roots, .choice_count = 1, .transients = &target, .transient_count = 1});
}

static void element_images(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
vrx_material_handle_t plain, vrx_material_handle_t alternate, vrx_pipeline_handle_t original)
{
	static const uint32_t tinted[] =
#include "tint_spv.h"
	;
	vrx_execution_plan_t *plan             = element_plan((vrx_layout_t){0});
	vrx_pipeline_handle_t replacement_pipe = make_pipeline(r, !device, tinted, sizeof tinted, (vrx_layout_t){0});
	vrx_element_table_t  *old              = vrx_elements_create(3);
	vrx_element_handle_t  h[3], new_handle;
	vrx_material_views_t  pair;
	assert(plan && old && vrx_renderer_material_views(r, alternate, &pair));
	for (unsigned i = 0; i < 3; i++) {
		h[i] = vrx_element_insert(old, i, (vrx_element_desc_t){i + 1, plain.id, original.id, {0}});
		assert(h[i].generation);
	}
	assert(vrx_elements_publish(old) && vrx_elements_retain(old) && vrx_elements_retain(old));
	vrx_element_table_t *current = vrx_elements_edit(old);
	assert(current && vrx_element_remove(current, h[0]));
	new_handle = vrx_element_insert(current, 0, (vrx_element_desc_t){3, alternate.id, replacement_pipe.id, {0}});
	assert(new_handle.generation && vrx_element_update(current, h[2], (vrx_element_desc_t){1, plain.id, original.id, {0}}));
	assert(vrx_elements_publish(current) && !vrx_element_get(current, h[0]));
	vrx_elements_release(old);

	uint8_t      reference[3][BYTES], pixels[BYTES];
	vrx_output_t keys[3] = {0};
	enum { REBUILD,
		RETAINED,
		REVERSE_DEPTH,
		STALE_CAMERA };
	for (unsigned trial = REBUILD; trial <= STALE_CAMERA; trial++) {
		bool persistent = trial != REBUILD;
		for (unsigned frame = 0; frame < 3; frame++) {
			unsigned             camera      = frame % 2;
			bool                 replacement = frame == 2;
			vrx_element_table_t *view        = replacement ? current : old;
			assert(vrx_renderer_begin_plan(r, plan, 0, (vrx_texture_view_t){0}));
			vrx_encoder_t e = vrx_renderer_encoder(r, 0);
			assert(!vrx_transient_output(keys[frame]));
			if (persistent)
				for (unsigned j = frame + 1; j < 3; j++)
					assert(vrx_transient_output(keys[j]));
			assert(vrx_graph_texture(e, 2, pair.views[0]) && vrx_graph_texture(e, 3, pair.views[1]));
			float *v = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 9, {0, 8, 4}});
			assert(v);
			for (unsigned row = 0; row < 3; row++) {
				/* Leave part of each triangle visible outside the overlap. */
				float y = replacement && row == 2 ? .375f : row;
				memcpy(v + row * 6, (float[]){0, y, 1, y, 2, y}, 24);
			}
			for (unsigned n = 0; n < 3; n++) {
				unsigned i = persistent ? 2 - n : n;
				if (i == camera + 1)
					continue;
				unsigned                  row     = replacement ? 2 - i : i;
				vrx_material_handle_t     mat     = replacement && !i ? alternate : plain;
				vrx_element_desc_t        rebuilt = {row + 1, mat.id, replacement && !i ? replacement_pipe.id : original.id, {0}};
				const vrx_element_desc_t *d       = persistent ? vrx_element_get(view, replacement && !i ? new_handle : h[i]) : &rebuilt;
				assert(d);
				vrx_version_id_t samples[] = {2, d->material == alternate.id ? 3u : 2u};
				unsigned         depth     = camera ? 2 - i : i;
				if (trial == REVERSE_DEPTH && replacement)
					depth = 2 - depth;
				unsigned          position = trial == STALE_CAMERA && replacement ? 1 : camera;
				vrx_graph_array_t draw     = {.id = 1, .vertices = 1, .vertex_range = {3 * (d->geometry - 1), 3}, .instance_count = camera + 1, .bindings = {.sequence = i, .depth = depth, .pipeline = {d->pipeline}, .material = {d->material}, .samples = samples, .sample_count = 2}, .model = {[0] = 1, [5] = 1, [12] = position * .125f}};
				assert(vrx_graph_draw_array(e, &draw));
			}
			keys[frame] = vrx_plan_output(e, 4);
			if (trial == STALE_CAMERA)
				vrx_elements_release(view);
			assert(vrx_renderer_end(r) && vrx_transient_output(keys[frame]));
		}
		for (unsigned j = 0; j < 3; j++) {
			read_color(device, download, keys[j], pixels);
			if (!persistent)
				memcpy(reference[j], pixels, BYTES);
			else {
				unsigned changed = 0;
				for (unsigned k = 0; k < BYTES; k += 4)
					changed += !!memcmp(pixels + k, reference[j] + k, 4);
				assert(!!changed == (trial >= REVERSE_DEPTH && j == 2));
				if (j == 2)
					printf("retained backend=%s trial=%u changed=%u\n", device ? "sdl" : "vulkan", trial, changed);
			}
		}
	}
	assert(memcmp(reference[0], reference[1], BYTES) && memcmp(reference[0], reference[2], BYTES));
	assert(vrx_renderer_begin_plan(r, plan, 0, (vrx_texture_view_t){0}));
	vrx_encoder_t e         = vrx_renderer_encoder(r, 0);
	vrx_output_t  cancelled = vrx_plan_output(e, 4);
	assert(vrx_renderer_cancel(r) && !vrx_transient_output(cancelled));
	assert(!vrx_transient_output(keys[0]) && vrx_transient_output(keys[1]) && vrx_transient_output(keys[2]));
	vrx_plan_release(plan);
	assert(vrx_renderer_release_pipeline(r, replacement_pipe));
}

/* Keep the extent fixed. Only the instance interpretation changes.
 * The shader verifies every word of two 16 or 48 byte records. */
static void element_layouts(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
vrx_material_handle_t plain, vrx_material_handle_t alternate)
{
	const vrx_layout_t   layouts[] = {{10, 16, 16}, {10, 16, 16}, {11, 48, 16}};
	vrx_material_views_t pair;
	assert(vrx_renderer_material_views(r, alternate, &pair));
	vrx_element_desc_t    rebuilt[3];
	vrx_element_table_t  *revision[3];
	vrx_element_handle_t  h;
	vrx_execution_plan_t *plans[] = {element_plan(layouts[0]), element_plan(layouts[2])};
	assert(plans[0] && plans[1]);
	for (unsigned i = 0; i < 3; i++) {
		vrx_pipeline_handle_t pipe = make_pipeline(r, !device, instance_code, sizeof instance_code, layouts[i]);
		rebuilt[i]                 = (vrx_element_desc_t){i == 2 ? 2 : 1, i == 1 ? alternate.id : plain.id, pipe.id, layouts[i]};
		revision[i]                = i ? vrx_elements_edit(revision[i - 1]) : vrx_elements_create(1);
		if (i)
			assert(vrx_element_update(revision[i], h, rebuilt[i]));
		else {
			h = vrx_element_insert(revision[0], 0, rebuilt[0]);
			assert(h.generation);
		}
		assert(vrx_elements_publish(revision[i]));
	}
	uint8_t reference[3][BYTES], pixels[BYTES];
	for (unsigned persistent = 0; persistent < 2; persistent++) {
		vrx_output_t keys[3];
		for (unsigned i = 0; i < 3; i++) {
			const vrx_element_desc_t *d = persistent ? vrx_element_get(revision[i], h) : &rebuilt[i];
			assert(d);
			unsigned row        = d->geometry - 1;
			unsigned compatible = i == 2;
			unsigned initial    = persistent ? 0 : compatible;
			for (unsigned plan = initial; plan <= compatible; plan++) {
				assert(vrx_renderer_begin_plan(r, plans[plan], 0, (vrx_texture_view_t){0}));
				vrx_encoder_t e = vrx_renderer_encoder(r, 0);
				assert(vrx_graph_texture(e, 2, pair.views[0]) && vrx_graph_texture(e, 3, pair.views[1]));
				float    *v     = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 9, {0, 8, 4}});
				uint16_t *idx   = vrx_graph_alloc(e, 5, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
				uint32_t *words = vrx_graph_alloc(e, 6, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 96 / d->layout.stride, d->layout});
				assert(v && idx && words);
				memset(v, 0, 72);
				memcpy(v, (float[]){0, row, 1, row, 2, row}, 24);
				memcpy(idx, (uint16_t[]){0, 1, 2}, 6);
				for (unsigned j = 0; j < 24; j++)
					words[j] = (row + 1) * 1000 + j;
				assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 1, .mesh = {1, 5}, .instances = 6, .instance_range = {0, 2}, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS, .bindings = {.pipeline = {d->pipeline}, .material = {d->material}, .sequence = 10 + row, .samples = (vrx_version_id_t[]){2, d->material == alternate.id ? 3u : 2u}, .sample_count = 2}}));
				keys[i] = vrx_plan_output(e, 4);
				if (i == 2 && !plan) {
					assert(!vrx_renderer_compile(r) && r->backend.ring.mapped_base);
					assert(strstr(vrx_logical_error(), "incompatible plan buffer layout"));
					assert(vrx_renderer_cancel(r) && !vrx_transient_output(keys[i]));
				} else
					assert(vrx_renderer_end(r));
			}
			if (persistent) {
				assert(vrx_renderer_release_pipeline(r, (vrx_pipeline_handle_t){d->pipeline}));
				vrx_elements_release(revision[i]);
			}
		}
		for (unsigned i = 0; i < 3; i++) {
			read_color(device, download, keys[i], pixels);
			if (persistent)
				assert(!memcmp(reference[i], pixels, BYTES));
			else
				memcpy(reference[i], pixels, BYTES);
			unsigned y = i == 2 ? 40 : 56;
			assert(!memcmp(pixels + 4 * (y * SIDE + 16), (uint8_t[]){255, 255, i == 1 ? 255 : 0, 255}, 4));
		}
	}
	vrx_plan_release(plans[0]);
	vrx_plan_release(plans[1]);
}
