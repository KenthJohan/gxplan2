#pragma once
#include "../../src/rendering/recording/declarations.h"

static const uint32_t instance_code[] =
#include "instances_spv.h"
;

/* Each compute dispatch replaces only the two middle records. The vertex
 * shader checks every word and both logical IDs. Read back the entire
 * reservation separately to catch writes outside the selected subrange. */
static void instance_images(vrx_renderer_t *r, vrx_render_draw_t draw, SDL_GPUDevice *device,
SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	const vrx_layout_t    layouts[] = {{10, 16, 16}, {11, 48, 16}, {12, 64, 16}, {13, 80, 16}};
	vrx_pipeline_handle_t shaders[4];
	uint32_t              words[4][40] = {0};
	for (unsigned i = 0; i < 4; i++) {
		shaders[i] = make_pipeline(r, !device, instance_code, sizeof instance_code, layouts[i]);
		for (unsigned j = 0; j < 40; j++)
			words[i][j] = (i + 1) * 1000 + j;
	}
	vrx_buffer_handle_t input;
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){sizeof words, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, words, &input));
	vrx_compute_handle_t copy;
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){buffer_code, sizeof buffer_code, 1, 1}, &copy));
	vrx_material_views_t views;
	assert(vrx_renderer_material_views(r, draw.material, &views));
	vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	unsigned           slots = 0;
	for (unsigned frame = 0; frame < 4; frame++) {
		assert(vrx_renderer_begin_graph(r, color));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){input, 0, sizeof words}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_texture(e, 2, views.views[0]));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .color = {.output = 3, .clear = {0, 0, 1, 1}}}));
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 3));
		float    *vertices = vrx_graph_alloc(e, 4, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 12, {0, 8, 4}});
		uint16_t *indices  = vrx_graph_alloc(e, 5, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
		assert(vertices && indices);
		memcpy(indices, (uint16_t[]){0, 1, 2}, 6);
		vrx_version_t arrays[4];
		for (unsigned i = 0; i < 4; i++) {
			uint32_t stride = layouts[i].stride;
			void    *array  = vrx_graph_alloc(e, 6 + i, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, layouts[i]});
			assert(array);
			memset(array, 0x55, stride * 4);
			assert(vrx_graph_replace(e, 10 + i, 6 + i));
			assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = i + 2, .pipeline = copy, .groups = {2 * stride / 4, 1, 1}, .reads = {1}, .read_ranges = {{i * sizeof words[0], 2 * stride}}, .writes = {10 + i}, .write_ranges = {{stride, 2 * stride}}}));
			memcpy(vertices + i * 6, (float[]){0, i, 1, i, 2, i}, 24);
			assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 1, .mesh = {4, 5}, .vertex_range = {i * 3, 3}, .instances = 10 + i, .instance_range = {1, 2}, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS, .bindings = {.sequence = 10 + i, .pipeline = shaders[i], .material = draw.material, .samples = (vrx_version_id_t[]){2, 2}, .sample_count = 2}}));
		}
		assert(vrx_renderer_compile(r));
		for (unsigned i = 0; i < 4; i++)
			assert(vrx_renderer_upload_version(r, 2 + i, 6 + i, arrays + i));
		vrx_logical_t *logical = vrx_expand_recording(r->frame.recording->joined);
		assert(logical);
		unsigned selected = 0;
		for (unsigned k = 0; k < logical->desc->work_count; k++) {
			const vrx_work_group_t *group = logical->groups + k;
			if (group->work->id != 1)
				continue;
			for (size_t j = 0; j < group->access_count; j++) {
				const vrx_access_t *use = group->accesses + j;
				if (use->role != VRX_ACCESS_STORAGE)
					continue;
				unsigned i = use->version - 10;
				assert(i < 4 && use->intent == VRX_READ);
				assert(use->range.buffer.byte_offset == arrays[i].extent.buffer.byte_offset + layouts[i].stride);
				assert(use->range.buffer.byte_size == 2 * layouts[i].stride);
				selected |= 1u << i;
			}
		}
		assert(selected == 15);
		vrx_logical_free(logical);
		slots |= 1u << r->backend.ring.frame_index;
		assert(vrx_renderer_submit(r));
		assert(vrx_renderer_stats(r).compile.dispatches == 4 && vrx_renderer_stats(r).compile.emitted_draws == 4);
		for (unsigned i = 0; i < 4; i++) {
			uint8_t want[320];
			memset(want, 0x55, sizeof want);
			memcpy(want + layouts[i].stride, words[i], 2 * layouts[i].stride);
			check_bytes(r, device, download, arrays[i].extent.buffer, want);
		}
		uint8_t pixels[BYTES];
		if (device)
			download_sdl(device, target, download, pixels);
		else
			test_download(&images, pixels);
		for (unsigned y = 8; y < SIDE; y += 16)
			for (unsigned x = 16; x < SIDE; x += 32)
				assert(!memcmp(pixels + 4 * (y * SIDE + x), (uint8_t[]){255, 255, 0, 255}, 4));
	}
	assert(slots == 7);
	for (unsigned i = 0; i < 4; i++)
		assert(vrx_renderer_release_pipeline(r, shaders[i]));
	assert(vrx_renderer_release_compute(r, copy) && vrx_renderer_release_buffer(r, input));
}
