#pragma once
#include "readback.h"

/* Copy a full seed, replace its middle word after another copy reads it,
 * and check both the captured old word and the complete patched result. */
static void copy_only(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download)
{
	const uint32_t      seed[] = {101, 202, 303, 404};
	vrx_buffer_handle_t buffers[3];
	for (unsigned i = 0; i < 3; i++)
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){16, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, i ? NULL : seed, buffers + i));
	vrx_backend_state_t *state  = r->backend.state;
	vrx_buffer_slice_t   source = {buffers[0], 0, 16}, patched = {buffers[1], 0, 16}, captured = {buffers[2], 0, 4};
	for (unsigned dead = 0; dead < 2; dead++) {
		unsigned slot = state->slot;
		assert(vrx_renderer_begin_graph(r, (vrx_texture_view_t){0}));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		assert(vrx_graph_buffer(e, 1, source, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_buffer(e, 2, patched, VRX_PRODUCED) && vrx_graph_buffer(e, 3, captured, VRX_PRODUCED));
		assert(vrx_graph_replace(e, 4, 2));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 4, .read = {12, 4}, .write = {4, 4}}));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 5, .source = 2, .destination = 3, .read = {4, 4}}));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 3, .source = 1, .destination = 2}));
		if (!dead)
			assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 3) && vrx_graph_root(e, VRX_ROOT_READBACK, 4));
		assert(vrx_renderer_end(r));
		vrx_renderer_stats_t stats = vrx_renderer_stats(r);
		assert(stats.compile.declared_groups == 3 && stats.compile.live_groups == (dead ? 0u : 3u));
		if (dead)
			assert(!stats.command_bytes && state->slot == slot && !state->pending[slot]);
		else {
			assert(state->pending[slot] && state->slot == (slot + 1) % VRX_FRAMES_IN_FLIGHT);
			assert(stats.compile.emitted_copies == 3);
			check_bytes(r, device, download, captured, seed + 1);
			check_bytes(r, device, download, patched, (uint32_t[]){101, 404, 303, 404});
		}
	}
	// The second move must read the first replacement before copying it.
	assert(vrx_renderer_begin_graph(r, (vrx_texture_view_t){0}));
	vrx_encoder_t e = vrx_renderer_encoder(r, 0);
	assert(vrx_graph_buffer(e, 1, source, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_replace(e, 2, 1) && vrx_graph_replace(e, 3, 2));
	assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 2, .destination = 3, .read = {4, 4}, .write = {8, 4}}));
	assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 2, .source = 1, .destination = 2, .read = {0, 4}, .write = {4, 4}}));
	assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 3) && vrx_renderer_end(r));
	assert(vrx_renderer_stats(r).compile.emitted_copies == 2);
	check_bytes(r, device, download, source, (uint32_t[]){101, 101, 101, 404});
	for (unsigned i = 0; i < 3; ++i)
		assert(vrx_renderer_release_buffer(r, buffers[i]));
}

/* Two hardware instances read adjacent matrices. Only the first update
 * makes instance zero valid. The second invalidates instance one. */
static void copy_images(vrx_renderer_t *r, vrx_render_draw_t draw, SDL_GPUDevice *device,
SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, vrx_compile_mode_t mode)
{
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, draw.material, &red_pair));
	for (unsigned between = 0; between <= 1; ++between) {
		vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
		assert(vrx_renderer_begin_graph(r, color));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		void         *input[6];
		for (unsigned i = 0; i < 3; i++)
			input[i] = vrx_graph_alloc(e, i + 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, i == 2 ? 4 : 64, 4}});
		input[3] = vrx_graph_alloc(e, 4, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
		input[4] = vrx_graph_alloc(e, 5, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
		input[5] = vrx_graph_alloc(e, 6, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}});
		for (unsigned i = 0; i < 6; i++)
			assert(input[i]);
		float old[64], final[64];
		memset(old, 0x35, sizeof(old));
		old[16] = 0;
		old[21] = old[37] = 1;
		old[32]           = 2;
		memcpy(final, old, sizeof(final));
		final[16] = 1;
		final[32] = 0;
		final[60] = 5;
		memcpy(input[0], final + 16, 64);
		memcpy(input[1], final + 32, 64);
		memcpy(input[2], final + 60, 4);
		memcpy(input[3], (float[]){0, 0, 1, 0, 2, 0}, 24);
		memcpy(input[4], (uint16_t[]){0, 1, 2}, 6);
		memcpy(input[5], old, sizeof(old));
		assert(vrx_graph_replace(e, 7, 6) && vrx_graph_replace(e, 8, 7));
		assert(vrx_graph_texture(e, 9, red_pair.views[0]));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 2, .source = 2, .destination = 8, .write = {128, 64}}));
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 9, .mesh = {4, 5}, .instances = between ? 7 : 8, .instance_range = {1, 2}, .bindings = {.pipeline = draw.pipeline, .material = draw.material, .samples = (vrx_version_id_t[]){9, 9}, .sample_count = 2}, .color = {.output = 10, .clear = {0, 0, 1, 1}}}));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 7, .write = {64, 64}}));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 12, .source = 3, .destination = 8, .write = {240, 4}}));
		assert(vrx_graph_root(e, VRX_ROOT_READBACK, 8) && vrx_graph_root(e, VRX_ROOT_EXPORT, 10));
		assert(vrx_renderer_compile(r));
		vrx_version_t payload;
		assert(vrx_renderer_upload_version(r, 5, 6, &payload));
		vrx_compile_stats_t stats     = vrx_renderer_stats(r).compile;
		unsigned            scheduled = between || mode == VRX_COMPILE_REFERENCE ? 3 : 2;
		assert(stats.requested_copies == 10 && stats.emitted_copies == scheduled + (mode == VRX_COMPILE_REFERENCE ? 7 : 3));
		assert(stats.transferred_bytes == 156 + 8 + 256 + 32 + 132 && stats.useful_bytes + 2 == stats.transferred_bytes);
		assert(vrx_renderer_submit(r));
		check_bytes(r, device, download, payload.extent.buffer, final);
		uint8_t pixels[BYTES];
		if (device)
			download_sdl(device, target, download, pixels);
		else
			test_download(&images, pixels);
		/* Row zero of the independent explicit control, with the other
		 * rows cleared. The shader encodes matrix validity in green. */
		for (unsigned y = 0; y < SIDE; ++y)
			for (unsigned x = 0; x < SIDE; ++x) {
				unsigned i       = 4 * (y * SIDE + x);
				uint8_t  want[4] = {0, 0, 255, 255};
				if (y >= 42)
					memcpy(want, expected + i, 4);
				if (!between && x >= SIDE / 2)
					want[1] = 0;
				assert(!memcmp(pixels + i, want, 4));
			}
	}
	copy_only(r, device, download);
}
