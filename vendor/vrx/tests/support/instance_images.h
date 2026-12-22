#pragma once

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
		vrx_version_t v[13] = {
		{.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {input, 0, sizeof words}}},
		{.id = 2, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = views.views[0]}},
		{.id = 3, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}}};
		vrx_logical_draw_t d[4];
		vrx_attachment_t   a = {.view = color, .output = 3, .clear = {0, 0, 1, 1}};
		vrx_dispatch_t     dispatch[4];
		vrx_access_t       uses[4][2];
		vrx_work_t         work[5] = {{.id = 1, .render = &(vrx_render_group_t){&a, 1, d, 4}}};
		for (unsigned i = 0; i < 4; i++)
			work[i + 1] = dispatch_work(i + 2, dispatch + i, uses[i]);
		vrx_logical_phase_t phase = {1, VRX_PHASE_STRICT, &work[0].id, 1};
		vrx_logical_desc_t  desc  = {.versions = v, .version_count = 13, .work = work, .work_count = 5, .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 3}, .root_count = 1, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = 1};
		assert(vrx_renderer_begin_graph(r, &desc));
		vrx_gring_slice_t vertices, indices, arrays[4];
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 12, {0, 8, 4}}, &vertices));
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}}, &indices));
		memcpy(indices.cpu_ptr, (uint16_t[]){0, 1, 2}, 6);
		assert(vrx_renderer_producer_version(r, vertices.request, 4, v + 3));
		assert(vrx_renderer_producer_version(r, indices.request, 5, v + 4));
		vrx_encoder_t    e         = vrx_renderer_encoder(r, 0);
		vrx_version_id_t samples[] = {2, 2};
		for (unsigned i = 0; i < 4; i++) {
			uint32_t stride = layouts[i].stride;
			assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, layouts[i]}, arrays + i));
			memset(arrays[i].cpu_ptr, 0x55, stride * 4);
			assert(vrx_renderer_producer_version(r, arrays[i].request, 6 + i, v + 5 + i));
			v[9 + i]                 = (vrx_version_t){.id = 10 + i, .previous = 6 + i, .extent = v[5 + i].extent};
			vrx_buffer_slice_t slice = arrays[i].destination;
			slice.byte_offset += stride;
			slice.byte_size = 3 * stride;
			dispatch[i]     = (vrx_dispatch_t){copy, {2 * stride / 4, 1, 1}};
			uses[i][0]      = compute_access(1, VRX_READ, i * sizeof words[0], 2 * stride);
			uses[i][1]      = compute_access(10 + i, VRX_WRITE, slice.byte_offset, 2 * stride);
			memcpy((uint8_t *)vertices.cpu_ptr + 24 * i, (float[]){0, i, 1, i, 2, i}, 24);
			vrx_geometry_t g = {.vertices = vertices.destination, .indices = indices.destination, .vertex_stride = 8, .count = 3, .index_format = VRX_INDEX_U16};
			g.vertices.byte_offset += 24 * i;
			g.vertices.byte_size = 24;
			draw.pipeline        = shaders[i];
			draw.work            = 1;
			draw.sequence        = 10 + i;
			d[i]                 = (vrx_logical_draw_t){.geometry = g, .vertices = 4, .indices = 5, .material = views, .samples = samples, .instances = slice, .instance_stride = stride, .instance_version = 10 + i, .sequence = draw.sequence, .instance_count = 2, .indexed_flags = VRX_GCMD_INDEXED_LOGICAL_IDS, .handles = {draw.pipeline, draw.material}};
			assert(vrx_render_indexed(e, draw, &(vrx_gcmd_indexed_t){g, slice, 2, d[i].indexed_flags, arrays[i].instance_owner}));
		}
		vrx_logical_t *logical = vrx_logical_build(&desc);
		assert(logical);
		for (unsigned i = 0; i < 4; i++) {
			const vrx_access_t *read = &logical->groups[0].accesses[3 + 5 * i];
			assert(read->version == 10 + i && read->range.buffer.byte_offset == d[i].instances.byte_offset && read->range.buffer.byte_size == 2 * layouts[i].stride);
		}
		vrx_logical_free(logical);
		slots |= 1u << r->backend.ring.frame_index;
		assert(vrx_renderer_end(r));
		assert(vrx_renderer_stats(r).compile.dispatches == 4 && vrx_renderer_stats(r).compile.emitted_draws == 4);
		for (unsigned i = 0; i < 4; i++) {
			uint8_t want[320];
			memset(want, 0x55, sizeof want);
			memcpy(want + layouts[i].stride, words[i], 2 * layouts[i].stride);
			check_bytes(r, device, download, arrays[i].destination, want);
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
