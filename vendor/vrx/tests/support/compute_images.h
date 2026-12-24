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
	vrx_encoder_t e = vrx_graph_begin(r, (vrx_texture_view_t){0});
	assert(vrx_graph_buffer(e, 6, (vrx_buffer_slice_t){buffers[3], 4, 8}, VRX_PRODUCED));
	assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 11, .source = 5, .destination = 6}));
	adjacent_updates(e, buffers, read_pair(pipeline), (vrx_buffer_slice_t){buffers[2], 8, 8});
	assert(vrx_graph_root(e, VRX_ROOT_READBACK, 6) && vrx_renderer_end(r));
	vrx_compile_stats_t stats = vrx_renderer_stats(r).compile;
	assert(stats.dispatches == 1 && stats.emitted_copies == 3 && !stats.emitted_draws);
	check_bytes(r, device, download, (vrx_buffer_slice_t){buffers[1], 0, 16}, (uint32_t[]){1, 20, 30, 4});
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
	vrx_encoder_t      e     = vrx_graph_begin(r, color);
	assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){input, 0, sizeof(models)}, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_buffer(e, 10, (vrx_buffer_slice_t){temp, 0, 128}, VRX_PRODUCED));
	assert(vrx_graph_replace(e, 2, 10));
	assert(vrx_graph_texture(e, 3, red_pair.views[0]));
	assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 11) && vrx_graph_root(e, VRX_ROOT_READBACK, 9));
	assert(vrx_graph_edge(e, 1, 12));
	const vrx_logical_phase_t phase = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
	assert(vrx_graph_pass(e, (vrx_logical_pass_t){1, &phase, 1}));
	float    *vertices = vrx_graph_alloc(e, 5, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 6, {0, 8, 4}});
	uint16_t *indices  = vrx_graph_alloc(e, 6, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
	void     *m        = vrx_graph_alloc(e, 7, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}});
	assert(vertices && indices && m);
	memcpy(vertices, (float[]){0, 0, 1, 0, 2, 0, 0, 1, 1, 1, 2, 1}, 48);
	memcpy(indices, (uint16_t[]){0, 1, 2}, 6);
	memset(m, 0x55, 128);
	vrx_graph_bindings_t bindings = {.pipeline = draw.pipeline, .material = draw.material, .samples = (vrx_version_id_t[]){3, 3}, .sample_count = 2};
	assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 8, .bindings = bindings, .mesh = {5, 6}, .vertex_range.count = 3, .instances = 8, .color = {.output = 4, .clear = {0, 0, 1, 1}}}));
	bindings.pipeline = array;
	bindings.sequence = 1;
	assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 12, .bindings = bindings, .vertices = 5, .vertex_range = {3, 3}, .model = {[5] = 1}, .instance_count = 2, .color = {.load = VRX_LOAD, .input = 4, .output = 11}}));
	assert(vrx_graph_replace(e, 8, 7) && vrx_graph_replace(e, 9, 8));
	if (copy)
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 9, .read = {128, 128}}));
	else
		assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 1, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {1}, .read_ranges = {{128, 128}}, .writes = {9}}));
	assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 4, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {2}, .writes = {8}}));
	assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 9, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {1}, .read_ranges = {{0, 128}}, .writes = {2}}));
	assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 11, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {1}, .read_ranges = {{128, 128}}, .writes = {10}, .observable = true}));
	assert(vrx_renderer_compile(r) && vrx_renderer_stats(r).compile.dispatches == (copy ? 3u : 4u));
	assert(vrx_renderer_release_compute(r, pipeline) && vrx_renderer_release_buffer(r, input) && vrx_renderer_release_buffer(r, temp));
	assert(vrx_renderer_compile(r) && vrx_renderer_stats(r).compile.emitted_draws == 2);
	vrx_version_t storage;
	assert(vrx_renderer_upload_version(r, 2, 7, &storage));
	if (exchange)
		reject_exchange(r, copy ? VRX_T2OP_COPY_BUFFER : VRX_T2OP_DISPATCH);
	assert(vrx_renderer_submit(r));
	check_bytes(r, device, download, storage.extent.buffer, models + 32);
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
