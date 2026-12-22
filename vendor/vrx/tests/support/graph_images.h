#pragma once
#include "readback.h"

/* Recreate the explicit ID image with three live groups. The first
 * phase resumes after the second view, which supplies the version it
 * loads. A dead red clear in that phase must never reach the device. */
static void graph_images(vrx_renderer_t *r, vrx_render_draw_t draw, vrx_material_handle_t alternate,
vrx_pipeline_handle_t array, SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	vrx_texture_view_t   color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_material_views_t red_pair, mixed;
	assert(vrx_renderer_material_views(r, draw.material, &red_pair));
	assert(vrx_renderer_material_views(r, alternate, &mixed));
	vrx_version_t v[9] = {0};
	v[3]               = (vrx_version_t){.id = 4, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = mixed.views[0]}};
	v[4]               = (vrx_version_t){.id = 5, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = mixed.views[1]}};
	for (unsigned i = 5; i < 9; ++i)
		v[i] = (vrx_version_t){.id = i + 1, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}};
	vrx_attachment_t attachments[] = {
	{.view = color, .output = 6, .clear = {0, 0, 1, 1}},
	{.view = color, .load = VRX_LOAD, .input = 6, .output = 7},
	{.view = color, .load = VRX_LOAD, .input = 7, .output = 8},
	{.view = color, .output = 9, .clear = {1, 0, 0, 1}}};
	vrx_logical_draw_t d[4];
	vrx_work_t         work[] = {
    {.id = 4, .render = &(vrx_render_group_t){attachments + 2, 1, d + 2, 2}},
    {.id = 20, .render = &(vrx_render_group_t){attachments + 1, 1, d + 1, 1}},
    {.id = 17, .render = &(vrx_render_group_t){attachments + 3, 1, NULL, 0}},
    {.id = 32, .render = &(vrx_render_group_t){attachments, 1, d, 1}}};
	vrx_logical_phase_t phases[] = {
	{10, VRX_PHASE_STRICT, (vrx_work_id_t[]){32, 17, 4}, 3},
	{11, VRX_PHASE_OPAQUE, (vrx_work_id_t[]){20}, 1}};
	vrx_logical_pass_t passes[] = {{31, phases, 1}, {32, phases + 1, 1}};
	vrx_root_t         root     = {VRX_ROOT_EXPORT, 8};
	vrx_logical_desc_t desc     = {.versions = v, .version_count = 9, .work = work, .work_count = 4, .passes = passes, .pass_count = 2, .roots = &root, .root_count = 1};
	assert(vrx_renderer_begin_graph(r, &desc));
	vrx_gring_slice_t vertices, indices, matrices, other;
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 72, 4}}, &vertices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 2}}, &indices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}}, &matrices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &other));
	memset(other.cpu_ptr, 0, 64);
	memcpy(indices.cpu_ptr, (uint16_t[]){0, 1, 2}, 6);
	memset(matrices.cpu_ptr, 0, 128);
	float *models = matrices.cpu_ptr;
	models[0] = models[5] = models[21] = 1;
	models[16]                         = 2;
	memcpy(models + 32, models, 128);
	vrx_version_id_t samples[] = {4, 4, 5};
	vrx_encoder_t    worker    = vrx_renderer_encoder(r, 0);
	for (int i = 3; i >= 0; --i) {
		unsigned row = i == 3 ? 2 : (unsigned)i;
		memcpy((char *)vertices.cpu_ptr + row * 24, (float[]){0, row, 1, row, 2, row}, 24);
		vrx_geometry_t g = {.vertices = vertices.destination, .vertex_stride = 8, .count = 3};
		g.vertices.byte_offset += row * 24;
		g.vertices.byte_size   = 24;
		vrx_render_draw_t meta = draw;
		meta.sequence          = 40 + i;
		meta.work              = (unsigned[]){32, 20, 4, 4}[i];
		d[i]                   = (vrx_logical_draw_t){.sequence = meta.sequence, .instance_count = 2, .vertices = 1, .material = i == 3 ? mixed : red_pair, .samples = samples + (i == 3)};
		if (row == 2) {
			meta.pipeline = array;
			if (i == 3)
				meta.material = alternate;
			assert(vrx_render_array(worker, meta, &(vrx_gcmd_array_t){.geometry = g, .instance_count = 2, .model_matrix = {[5] = 1}}));
		} else {
			g.indices      = indices.destination;
			g.index_format = VRX_INDEX_U16;
			d[i].indices   = 2;
			d[i].instances = matrices.destination;
			d[i].instances.byte_offset += row * 128;
			d[i].instances.byte_size = 128;
			d[i].instance_stride     = 64;
			d[i].instance_version    = 3;
			d[i].indexed_flags       = row ? VRX_GCMD_INDEXED_LOGICAL_IDS : 0;
			assert(vrx_render_indexed(worker, meta, &(vrx_gcmd_indexed_t){g, d[i].instances, 2, d[i].indexed_flags, matrices.instance_owner}));
		}
		d[i].geometry         = g;
		d[i].handles.pipeline = meta.pipeline;
		d[i].handles.material = meta.material;
	}
	assert(vrx_renderer_producer_version(r, vertices.request, 1, v));
	assert(vrx_renderer_producer_version(r, indices.request, 2, v + 1));
	assert(vrx_renderer_producer_version(r, matrices.request, 3, v + 2));
	assert(vrx_renderer_compile(r));
	vrx_version_t old;
	assert(vrx_renderer_upload_version(r, other.request + 1, 10, &old));
	assert(vrx_renderer_compile(r));
	assert(!vrx_logical_build(&(vrx_logical_desc_t){.versions = &old, .version_count = 1}));
	/* Neither the live description nor the generated table can attest to
	 * the selected record. Mutate each independently after the last compile. */
	memset(d, 0, sizeof d);
	vrx_version_t table;
	assert(vrx_renderer_upload_version(r, other.request + 1, 10, &table));
	vrx_instance_record_t *rows = (void *)vrx_record_address(&r->backend.ring, table.write.source);
	uint32_t               base = matrices.destination.byte_offset;
	assert(rows[0].byte_offset == base && rows[3].byte_offset == base + 3 * 64);
	uint32_t substitutions[] = {base + 3 * 64, other.destination.byte_offset, UINT32_MAX};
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
			vrx_logical_phase_t phase = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){17}, 1};
			vrx_logical_pass_t  pass  = {1, &phase, 1};
			root.version              = 9;
			vrx_logical_desc_t clear  = {.versions = v + 8, .version_count = 1, .work = work + 2, .work_count = 1, .passes = &pass, .pass_count = 1, .roots = &root, .root_count = step == 1};
			assert(vrx_renderer_begin_graph(r, &clear) && vrx_renderer_end(r));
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
