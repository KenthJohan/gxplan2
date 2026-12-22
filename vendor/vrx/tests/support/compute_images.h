#pragma once
#include "compute.h"

static const uint32_t buffer_code[] =
#include "buffer_spv.h"
;

/* No render boundaries at all. The intermediate pair must contain the
 * first replacement and the second original. A later copy saves both. */
static void compute_updates(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
vrx_compute_handle_t pipeline)
{
	const uint32_t      seed[][4] = {{10, 20, 30, 40}, {1, 2, 3, 4}, {7, 8, 9, 10}, {11, 12, 13, 14}};
	vrx_buffer_handle_t buffers[4];
	for (unsigned i = 0; i < 4; ++i)
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){16, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, seed[i], buffers + i));
	compute_fixture_t  f;
	vrx_logical_desc_t desc = adjacent_updates(&f, pipeline, buffers);
	vrx_version_t      v[6];
	memcpy(v, f.v, sizeof(f.v));
	v[5]               = (vrx_version_t){.id = 6, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {buffers[3], 4, 8}}};
	vrx_work_t work[]  = {copy_work(11, (vrx_access_t[]){transfer(5, VRX_READ, 8, 8), transfer(6, VRX_WRITE, 4, 8)}), f.work[0], f.work[1], f.work[2]};
	desc.versions      = v;
	desc.version_count = 6;
	desc.work          = work;
	desc.work_count    = 4;
	f.roots[1].version = 6;
	assert(vrx_renderer_begin_graph(r, &desc) && vrx_renderer_end(r));
	vrx_compile_stats_t stats = vrx_renderer_stats(r).compile;
	assert(stats.dispatches == 1 && stats.emitted_copies == 3 && !stats.emitted_draws);
	check_bytes(r, device, download, v[3].extent.buffer, (uint32_t[]){1, 20, 30, 4});
	check_bytes(r, device, download, (vrx_buffer_slice_t){buffers[2], 0, 16}, (uint32_t[]){7, 8, 20, 3});
	check_bytes(r, device, download, (vrx_buffer_slice_t){buffers[3], 0, 16}, (uint32_t[]){11, 20, 3, 14});
	for (unsigned i = 0; i < 4; ++i)
		assert(vrx_renderer_release_buffer(r, buffers[i]));
}

/* Force successive writes to temp before reading the second result into
 * the slot. The draw needs that version before a final dispatch zeros it. */
static void compute_images(vrx_renderer_t *r, vrx_render_draw_t draw, SDL_GPUDevice *device,
SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	vrx_compute_handle_t pipeline;
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){buffer_code, sizeof(buffer_code), 1, 1}, &pipeline));
	compute_updates(r, device, download, pipeline);
	float               models[64] = {[0] = 1, [5] = 1, [16] = 2, [21] = 1};
	vrx_buffer_handle_t input, temp;
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){sizeof(models), VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, models, &input));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){128, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, NULL, &temp));
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, draw.material, &red_pair));
	vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_version_t      v[10] = {
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {input, 0, sizeof(models)}}},
    {.id = 2, .previous = 10, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {temp, 0, 128}}},
    {.id = 3, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = red_pair.views[0]}},
    {.id = 4, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}}};
	vrx_dispatch_t dispatch = {pipeline, {32, 1, 1}};
	v[9]                    = (vrx_version_t){.id = 10, .extent = v[1].extent};
	vrx_access_t       uses[8];
	vrx_logical_draw_t d;
	vrx_attachment_t   a      = {.view = color, .output = 4, .clear = {0, 0, 1, 1}};
	vrx_work_t         work[] = {
    {.id = 8, .render = &(vrx_render_group_t){&a, 1, &d, 1}},
    dispatch_work(1, &dispatch, uses + 4), dispatch_work(4, &dispatch, uses + 2), dispatch_work(9, &dispatch, uses),
    dispatch_work(11, &dispatch, uses + 6)};
	work[4].observable          = true;
	vrx_logical_phase_t phase   = {1, 0, &work[0].id, 1};
	vrx_root_t          roots[] = {{VRX_ROOT_EXPORT, 4}, {VRX_ROOT_READBACK, 9}};
	vrx_logical_desc_t  desc    = {.versions = v, .version_count = 10, .work = work, .work_count = 5, .roots = roots, .root_count = 2, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = 1};
	assert(vrx_renderer_begin_graph(r, &desc));
	vrx_gring_slice_t vertices, indices, m;
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 24, 4}}, &vertices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 2}}, &indices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &m));
	memcpy(vertices.cpu_ptr, (float[]){0, 0, 1, 0, 2, 0}, 24);
	memcpy(indices.cpu_ptr, (uint16_t[]){0, 1, 2}, 6);
	memset(m.cpu_ptr, 0x55, 128);
	vrx_geometry_t g = {.vertices = vertices.destination, .indices = indices.destination, .vertex_stride = 8, .count = 3, .index_format = VRX_INDEX_U16};
	draw.work        = 8;
	draw.sequence    = 0;
	assert(vrx_render_indexed(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_indexed_t){g, m.destination, 2, 0, m.instance_owner}));
	d = (vrx_logical_draw_t){.geometry = g, .vertices = 5, .indices = 6, .material = red_pair, .samples = (vrx_version_id_t[]){3, 3}, .instances = m.destination, .instance_stride = 64, .instance_version = 8, .instance_count = 2, .handles = {draw.pipeline, draw.material}};
	assert(vrx_renderer_producer_version(r, vertices.request, 5, v + 4));
	assert(vrx_renderer_producer_version(r, indices.request, 6, v + 5));
	assert(vrx_renderer_producer_version(r, m.request, 7, v + 6));
	v[7]    = (vrx_version_t){.id = 8, .previous = 7, .extent = v[6].extent};
	v[8]    = (vrx_version_t){.id = 9, .previous = 8, .extent = v[6].extent};
	uses[0] = compute_access(1, VRX_READ, 0, 128);
	uses[1] = compute_access(2, VRX_WRITE, 0, 128);
	uses[2] = compute_access(2, VRX_READ, 0, 128);
	uses[3] = compute_access(8, VRX_WRITE, m.destination.byte_offset, 128);
	uses[4] = compute_access(1, VRX_READ, 128, 128);
	uses[5] = compute_access(9, VRX_WRITE, m.destination.byte_offset, 128);
	uses[6] = compute_access(1, VRX_READ, 128, 128);
	uses[7] = compute_access(10, VRX_WRITE, 0, 128);
	assert(vrx_renderer_compile(r) && vrx_renderer_stats(r).compile.dispatches == 4);
	assert(vrx_renderer_release_compute(r, pipeline) && vrx_renderer_release_buffer(r, input) && vrx_renderer_release_buffer(r, temp));
	assert(vrx_renderer_compile(r) && vrx_renderer_submit(r));
	check_bytes(r, device, download, m.destination, models + 32);
	uint8_t pixels[BYTES];
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download(&images, pixels);
	for (unsigned i = 0; i < BYTES; i += 4) {
		const uint8_t *want = i >= 4 * 42 * SIDE ? expected + i : (uint8_t[]){0, 0, 255, 255};
		assert(!memcmp(pixels + i, want, 4));
	}
}
