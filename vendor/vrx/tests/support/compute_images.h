#pragma once
#include "compute.h"
#include "readback.h"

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

/* Exchange only the two draw bodies. Copy the intervening pass boundaries
 * and overwrite verbatim, even when the binding sequences differ in size. */
static void reject_exchange(vrx_renderer_t *r, vrx_t2op_t overwrite)
{
	vrx_t2cmd_list_t *list  = &r->commands;
	const uint8_t    *bytes = list->buffer;
	size_t            start[2], end[2];
	unsigned          groups = 0, draws = 0, writes = 0;
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, bytes + pos, sizeof op);
		size_t size = vrx_t2_op_size(op);
		assert(size && size <= list->head - pos);
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_graph_pass_t pass;
			memcpy(&pass, bytes + pos, sizeof pass);
			assert(groups < 2 && pass.work == (groups ? 12u : 8u));
			start[groups] = pos + size;
		} else if (op == VRX_T2OP_DRAW_INDEXED || op == VRX_T2OP_DRAW_ARRAY) {
			assert(draws == groups && op == (groups ? VRX_T2OP_DRAW_ARRAY : VRX_T2OP_DRAW_INDEXED));
			++draws;
		} else if (op == VRX_T2OP_END_RENDER_PASS) {
			assert(groups < 2 && draws == groups + 1);
			end[groups++] = pos;
		} else if (groups == 1 && (op == VRX_T2OP_DISPATCH || op == VRX_T2OP_COPY_BUFFER)) {
			assert(op == overwrite);
			++writes;
		}
		pos += size;
	}
	assert(groups == 2 && writes == 1);
	uint8_t *swapped = malloc(list->head);
	assert(swapped);
	size_t first = end[0] - start[0], second = end[1] - start[1];
	memcpy(swapped, bytes, start[0]);
	memcpy(swapped + start[0], bytes + start[1], second);
	memcpy(swapped + start[0] + second, bytes + end[0], start[1] - end[0]);
	memcpy(swapped + end[1] - first, bytes + start[0], first);
	memcpy(swapped + end[1], bytes + end[1], list->head - end[1]);
	uint8_t *mapping = r->backend.ring.mapped_base;
	unsigned slot    = r->backend.state->slot;
	list->buffer     = swapped;
	assert(!vrx_renderer_submit(r));
	assert(mapping && r->backend.ring.mapped_base == mapping && r->backend.state->slot == slot);
	assert(!r->backend.state->pending[slot]);
	list->buffer = bytes;
	free(swapped);
}

/* The indexed row needs version 8. Replace both matrices with zeros for
 * version 9, then load the color and draw a separate row with no storage. */
static void overwrite_frame(vrx_renderer_t *r, vrx_render_draw_t draw, vrx_pipeline_handle_t array,
SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
vrx_compute_handle_t pipeline, bool copy, bool exchange, uint8_t pixels[BYTES])
{
	float               models[64] = {[0] = 1, [5] = 1, [16] = 2, [21] = 1};
	vrx_buffer_handle_t input, temp;
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){sizeof(models), VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, models, &input));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){128, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, NULL, &temp));
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, draw.material, &red_pair));
	vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_version_t      v[11] = {
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {input, 0, sizeof(models)}}},
    {.id = 2, .previous = 10, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {temp, 0, 128}}},
    {.id = 3, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = red_pair.views[0]}},
    {.id = 4, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}}};
	vrx_dispatch_t dispatch = {pipeline, {32, 1, 1}};
	v[9]                    = (vrx_version_t){.id = 10, .extent = v[1].extent};
	v[10]                   = (vrx_version_t){.id = 11, .extent = v[3].extent};
	vrx_access_t       uses[8];
	vrx_logical_draw_t d, row;
	vrx_attachment_t   a      = {.view = color, .output = 4, .clear = {0, 0, 1, 1}};
	vrx_attachment_t   load   = {.view = color, .load = VRX_LOAD, .input = 4, .output = 11};
	vrx_work_t         work[] = {
    {.id = 8, .render = &(vrx_render_group_t){&a, 1, &d, 1}},
    copy ? copy_work(1, uses + 4) : dispatch_work(1, &dispatch, uses + 4),
    dispatch_work(4, &dispatch, uses + 2), dispatch_work(9, &dispatch, uses),
    dispatch_work(11, &dispatch, uses + 6),
    {.id = 12, .render = &(vrx_render_group_t){&load, 1, &row, 1}}};
	work[4].observable          = true;
	vrx_logical_phase_t phase   = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
	vrx_root_t          roots[] = {{VRX_ROOT_EXPORT, 11}, {VRX_ROOT_READBACK, 9}};
	vrx_logical_desc_t  desc    = {.versions = v, .version_count = SDL_arraysize(v), .work = work, .work_count = SDL_arraysize(work), .roots = roots, .root_count = 2, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = 1, .edges = &(vrx_edge_t){1, 12}, .edge_count = 1};
	assert(vrx_renderer_begin_graph(r, &desc));
	vrx_gring_slice_t vertices, indices, m;
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 2, {0, 24, 4}}, &vertices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 2}}, &indices));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &m));
	memcpy(vertices.cpu_ptr, (float[]){0, 0, 1, 0, 2, 0, 0, 1, 1, 1, 2, 1}, 48);
	memcpy(indices.cpu_ptr, (uint16_t[]){0, 1, 2}, 6);
	memset(m.cpu_ptr, 0x55, 128);
	vrx_geometry_t g     = {.vertices = vertices.destination, .indices = indices.destination, .vertex_stride = 8, .count = 3, .index_format = VRX_INDEX_U16};
	g.vertices.byte_size = 24;
	draw.work            = 8;
	draw.sequence        = 0;
	assert(vrx_render_indexed(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_indexed_t){g, m.destination, 2, 0, m.instance_owner}));
	d    = (vrx_logical_draw_t){.geometry = g, .vertices = 5, .indices = 6, .material = red_pair, .samples = (vrx_version_id_t[]){3, 3}, .instances = m.destination, .instance_stride = 64, .instance_version = 8, .instance_count = 2, .handles = {draw.pipeline, draw.material}};
	draw = (vrx_render_draw_t){.work = 12, .sequence = 1, .pipeline = array, .material = draw.material};
	g    = (vrx_geometry_t){.vertices = g.vertices, .vertex_stride = 8, .count = 3};
	g.vertices.byte_offset += 24;
	assert(vrx_render_array(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_array_t){.geometry = g, .instance_count = 2, .model_matrix = {[5] = 1}}));
	row = (vrx_logical_draw_t){.geometry = g, .vertices = 5, .sequence = 1, .material = red_pair, .samples = d.samples, .instance_count = 2, .handles = {array, draw.material}};
	assert(vrx_renderer_producer_version(r, vertices.request, 5, v + 4));
	assert(vrx_renderer_producer_version(r, indices.request, 6, v + 5));
	assert(vrx_renderer_producer_version(r, m.request, 7, v + 6));
	v[7]    = (vrx_version_t){.id = 8, .previous = 7, .extent = v[6].extent};
	v[8]    = (vrx_version_t){.id = 9, .previous = 8, .extent = v[6].extent};
	uses[0] = compute_access(1, VRX_READ, 0, 128);
	uses[1] = compute_access(2, VRX_WRITE, 0, 128);
	uses[2] = compute_access(2, VRX_READ, 0, 128);
	uses[3] = compute_access(8, VRX_WRITE, m.destination.byte_offset, 128);
	uses[4] = copy ? transfer(1, VRX_READ, 128, 128) : compute_access(1, VRX_READ, 128, 128);
	uses[5] = copy ? transfer(9, VRX_WRITE, m.destination.byte_offset, 128) : compute_access(9, VRX_WRITE, m.destination.byte_offset, 128);
	uses[6] = compute_access(1, VRX_READ, 128, 128);
	uses[7] = compute_access(10, VRX_WRITE, 0, 128);
	assert(vrx_renderer_compile(r) && vrx_renderer_stats(r).compile.dispatches == (copy ? 3u : 4u));
	assert(vrx_renderer_release_compute(r, pipeline) && vrx_renderer_release_buffer(r, input) && vrx_renderer_release_buffer(r, temp));
	assert(vrx_renderer_compile(r) && vrx_renderer_stats(r).compile.emitted_draws == 2);
	if (exchange)
		reject_exchange(r, copy ? VRX_T2OP_COPY_BUFFER : VRX_T2OP_DISPATCH);
	assert(vrx_renderer_submit(r));
	check_bytes(r, device, download, m.destination, models + 32);
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download(&images, pixels);
	for (unsigned i = 0; i < BYTES; i += 4) {
		const uint8_t *want = i >= 4 * 22 * SIDE ? expected + i : (uint8_t[]){0, 0, 255, 255};
		assert(!memcmp(pixels + i, want, 4));
	}
}

static void compute_images(vrx_renderer_t *r, vrx_render_draw_t draw, vrx_pipeline_handle_t array,
SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	for (unsigned copy = 0; copy < 2; ++copy) {
		uint8_t control[BYTES], restored[BYTES];
		for (unsigned exchange = 0; exchange < 2; ++exchange) {
			vrx_compute_handle_t pipeline;
			assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){buffer_code, sizeof(buffer_code), 1, 1}, &pipeline));
			if (!copy && !exchange)
				compute_updates(r, device, download, pipeline);
			overwrite_frame(r, draw, array, device, target, download, pipeline, copy, exchange, exchange ? restored : control);
		}
		assert(!memcmp(control, restored, BYTES));
	}
}
