#pragma once
#include "readback.h"
#include "plan_inputs.h"
static vrx_execution_plan_t *image_plan(void)
{
	vrx_version_t versions[] = {
	plan_buffer(1, 1, 72, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(3, 3, 256, VRX_IMPORTED_INITIALIZED), plan_buffer(10, 10, 64, VRX_IMPORTED_INITIALIZED),
	plan_image(4, 4, VRX_IMPORTED_INITIALIZED), plan_image(5, 5, VRX_IMPORTED_INITIALIZED),
	plan_image(6, 6, VRX_PRODUCED), plan_image(7, 6, VRX_PRODUCED), plan_image(8, 6, VRX_PRODUCED), plan_image(9, 6, VRX_PRODUCED)};
	const vrx_plan_buffer_t rules[]  = {{1, {0, 8, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {1, 64, 64}, 0}, {10, {1, 64, 64}, 0}};
	vrx_attachment_t        colors[] = {plan_color(0, 6), plan_color(6, 7), plan_color(7, 8), plan_color(0, 9)};
	colors[3].clear[0]               = 1;
	colors[3].clear[2]               = 0;
	vrx_access_t        inputs[]     = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(4, VRX_ACCESS_SAMPLED), plan_read(5, VRX_ACCESS_SAMPLED),
	           plan_read(2, VRX_ACCESS_INDEX), plan_read(3, VRX_ACCESS_STORAGE)};
	vrx_render_group_t  render[4];
	vrx_work_t          work[4];
	const vrx_work_id_t ids[]    = {32, 20, 4, 17};
	const unsigned      counts[] = {5, 5, 3, 0};
	for (unsigned i = 0; i < 4; ++i) {
		render[i] = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		work[i]   = (vrx_work_t){.id = ids[i], .render = render + i, .accesses = inputs, .access_count = counts[i]};
	}
	const vrx_logical_phase_t phases[] = {{10, VRX_PHASE_STRICT, (vrx_work_id_t[]){32, 17, 4}, 3}, {20, VRX_PHASE_OPAQUE, ids + 1, 1}};
	const vrx_logical_pass_t  passes[] = {{31, phases, 1}, {20, phases + 1, 1}};
	const vrx_root_t          roots[]  = {{VRX_ROOT_EXPORT, 8}, {VRX_ROOT_EXPORT, 9}};
	const vrx_root_set_t      sets[]   = {{roots, 1}, {roots + 1, 1}, {0}};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = SDL_arraysize(versions), .buffers = rules, .buffer_count = SDL_arraysize(rules), .work = work, .work_count = 4, .passes = passes, .pass_count = 2, .choices = sets, .choice_count = 3});
}

/* Recreate the explicit ID image with three live groups. The first
 * phase resumes after the second view, which supplies the version it
 * loads. A dead red clear in that phase must never reach the device. */
static void graph_images(vrx_execution_plan_t *plan, vrx_renderer_t *r, vrx_render_draw_t draw, vrx_material_handle_t alternate,
vrx_pipeline_handle_t array, SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	vrx_texture_view_t   color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_material_views_t mixed;
	assert(vrx_renderer_material_views(r, alternate, &mixed));
	const vrx_graph_render_t clear = {.id = 17, .color = {.output = 9, .clear = {1, 0, 0, 1}}};
	vrx_encoder_t            e     = plan ? vrx_plan_begin(r, plan, 0, color) : vrx_graph_begin(r, color);
	assert(e.worker);
	assert(vrx_graph_texture(e, 4, mixed.views[0]) && vrx_graph_texture(e, 5, mixed.views[1]));
	if (!plan) {
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 4, .color = {.load = VRX_LOAD, .input = 7, .output = 8}}));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 20, .order = VRX_PHASE_OPAQUE, .color = {.load = VRX_LOAD, .input = 6, .output = 7}}));
		assert(vrx_graph_render(e, &clear));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 32, .color = {.output = 6, .clear = {0, 0, 1, 1}}}));
		const vrx_logical_phase_t phase = {10, VRX_PHASE_STRICT, (vrx_work_id_t[]){32, 17, 4}, 3};
		assert(vrx_graph_pass(e, (vrx_logical_pass_t){31, &phase, 1}));
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 8));
	}
	float    *vertices = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 9, {0, 8, 4}});
	uint16_t *indices  = vrx_graph_alloc(e, 2, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
	float    *models   = vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}});
	void     *other    = vrx_graph_alloc(e, 10, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}});
	assert(vertices && indices && models && other);
	memset(other, 0, 64);
	memcpy(indices, (uint16_t[]){0, 1, 2}, 6);
	memset(models, 0, 128);
	models[0] = models[5] = models[21] = 1;
	models[16]                         = 2;
	memcpy(models + 32, models, 128);
	vrx_version_id_t samples[] = {4, 4, 5};
	for (int i = 3; i >= 0; --i) {
		unsigned row = i == 3 ? 2 : (unsigned)i;
		memcpy(vertices + row * 6, (float[]){0, row, 1, row, 2, row}, 24);
		vrx_graph_bindings_t bindings = {.pipeline = row == 2 ? array : draw.pipeline, .material = i == 3 ? alternate : draw.material, .sequence = 40 + i, .samples = samples + (i == 3), .sample_count = 2};
		if (row == 2)
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 4, .bindings = bindings, .vertices = 1, .vertex_range = {row * 3, 3}, .instance_count = 2, .model = {[5] = 1}}));
		else
			assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = row ? 20 : 32, .bindings = bindings, .mesh = {1, 2}, .vertex_range = {row * 3, 3}, .instances = 3, .instance_range = {row * 2, 2}, .flags = row ? VRX_GCMD_INDEXED_LOGICAL_IDS : 0}));
	}
	assert(vrx_renderer_compile(r));
	vrx_version_t old;
	assert(vrx_renderer_upload_version(r, 4, 10, &old));
	assert(vrx_renderer_compile(r));
	assert(!vrx_logical_build(&(vrx_logical_desc_t){.versions = &old, .version_count = 1}));
	/* Neither the live description nor the generated table can attest to
	 * the selected record. Mutate each independently after the last compile. */
	memset(samples, 0, sizeof samples);
	vrx_version_t matrices, adjacent;
	assert(vrx_renderer_upload_version(r, 2, 3, &matrices) && vrx_renderer_upload_version(r, 3, 10, &adjacent));
	vrx_version_t table;
	assert(vrx_renderer_upload_version(r, 4, 10, &table));
	vrx_instance_record_t *rows = (void *)vrx_record_address(&r->backend.ring, table.write.source);
	uint32_t               base = matrices.extent.buffer.byte_offset;
	assert(rows[0].byte_offset == base && rows[3].byte_offset == base + 3 * 64);
	uint32_t substitutions[] = {base + 3 * 64, adjacent.extent.buffer.byte_offset, UINT32_MAX};
	for (unsigned i = 0; i < SDL_arraysize(substitutions); i++) {
		rows[0].byte_offset = substitutions[i];
		assert(!vrx_renderer_submit(r) && r->backend.ring.mapped_base);
	}
	rows[0].byte_offset = base + 64;
	rows[1].byte_offset = base;
	assert(!vrx_renderer_submit(r) && r->backend.ring.mapped_base);
	rows[0].byte_offset = base;
	rows[1].byte_offset = base + 64;
	rows[2].sequence++;
	assert(!vrx_renderer_submit(r) && r->backend.ring.mapped_base);
	rows[2].sequence--;
	rows[3].local_id = 0;
	assert(!vrx_renderer_submit(r) && r->backend.ring.mapped_base);
	rows[3].local_id = 1;
	assert(vrx_renderer_submit(r));
	assert(vrx_renderer_stats(r).compile.emitted_draws == 4);

	/* Check the interrupted draw, a clear with no packets and then a
	 * completely culled frame. The last must leave every pixel intact. */
	for (unsigned step = 0; step < 3; ++step) {
		if (step) {
			if (plan) {
				e = vrx_plan_begin(r, plan, step, color);
				assert(vrx_graph_texture(e, 4, mixed.views[0]) && vrx_graph_texture(e, 5, mixed.views[1]));
				memset(vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 9, {0, 8, 4}}), 0, 72);
				memset(vrx_graph_alloc(e, 2, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}}), 0, 6);
				memset(vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}}), 0, 256);
				memset(vrx_graph_alloc(e, 10, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}), 0, 64);
			} else {
				e = vrx_graph_begin(r, color);
				assert(vrx_graph_render(e, &clear));
				if (step == 1)
					assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 9));
			}
			assert(vrx_renderer_end(r));
			assert(vrx_renderer_stats(r).outcome == (step == 1 ? VRX_FRAME_SUBMITTED : VRX_FRAME_EMPTY));
			assert(vrx_renderer_stats(r).compile.declared_groups == (plan ? 4u : 1u) && vrx_renderer_stats(r).compile.live_groups == (step == 1));
			assert((vrx_renderer_stats(r).command_bytes != 0) == (step == 1));
		}
		uint8_t pixels[BYTES];
		if (device)
			download_sdl(device, target, download, pixels);
		else
			test_download(&images, pixels);
		if (!step)
			assert(!memcmp(expected, pixels, BYTES));
		else
			for (unsigned i = 0; i < BYTES; i += 4)
				assert(!memcmp(pixels + i, (uint8_t[]){255, 0, 0, 255}, 4));
	}
}
