#pragma once

static bool table_wait_failed(vrx_backend_state_t *state, uint32_t slot)
{
	assert(state->pending[slot]);
	return false;
}

static void reject_payload(vrx_renderer_t *r, vrx_buffer_handle_t other)
{
	const vrx_t2cmd_list_t *list = &r->commands;
	uint8_t                *copy = malloc(list->head);
	assert(copy);
	memcpy(copy, list->buffer, list->head);
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, copy + pos, sizeof op);
		if (op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER) {
			memcpy(copy + pos + offsetof(vrx_t2cmd_bind_storage_t, buffer), &other, sizeof other);
			reject_commands(r, copy, list->head);
			free(copy);
			return;
		}
		pos += vrx_t2_op_size(op);
	}
	abort();
}

/* Warm the proof on draw one, then substitute another live payload
 * with no pipeline transition to invalidate it on draw two. */
static void reject_inherited_payload(vrx_renderer_t *r, vrx_buffer_handle_t other)
{
	const vrx_t2cmd_list_t *list = &r->commands;
	unsigned                seen = 0;
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, list->buffer + pos, sizeof op);
		if (op == VRX_T2OP_DRAW_INDEXED && ++seen == 2) {
			vrx_t2cmd_bind_storage_t bind = {VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER, 0, other};
			uint8_t                 *copy = malloc(list->head + sizeof bind);
			assert(copy);
			memcpy(copy, list->buffer, pos);
			memcpy(copy + pos, &bind, sizeof bind);
			memcpy(copy + pos + sizeof bind, list->buffer + pos, list->head - pos);
			reject_commands(r, copy, list->head + sizeof bind);
			free(copy);
			return;
		}
		pos += vrx_t2_op_size(op);
	}
	abort();
}

/* Same geometry and pipeline throughout. Only payload backing, occupancy
 * and per-view selections distinguish the draws. Retire the first table
 * with two pending readers, then reuse its registry index. */
static void table_images(vrx_renderer_t *r, vrx_render_draw_t draw, SDL_GPUDevice *device,
SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, vrx_compile_mode_t mode)
{
	vrx_texture_view_t   color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_material_views_t m;
	assert(vrx_renderer_material_views(r, draw.material, &m));
	float               models[64]    = {[0] = 1, [5] = 1, [16] = 2, [21] = 1, [32] = 1, [37] = 1, [48] = 2, [53] = 1};
	uint32_t            generations[] = {7, 7, 9, 9};
	vrx_table_desc_t    desc          = {{1, 64, 64}, 4, generations};
	vrx_buffer_handle_t a, b, stale;
	assert(vrx_renderer_table(r, &desc, models, &a) && vrx_renderer_table(r, &desc, models, &b));
	stale          = a;
	generations[0] = 8;
	uint8_t  reference[BYTES];
	unsigned slots = 0;
	for (unsigned frame = 0; frame < 10; frame++) {
		bool packed  = frame == 0;
		bool split   = frame >= 2 && frame <= 4;
		bool invalid = frame == 1 || frame == 5;
		if (frame == 5) {
			generations[0] = 0; /* Vacancy rejects both old and future occupants. */
			generations[1] = 8;
			assert(vrx_renderer_table(r, &desc, models, &a) && a.id != stale.id);

			vrx_backend_state_t     *s       = r->backend.state;
			uint32_t                 slot    = s->slot;
			const vrx_backend_ops_t *ops     = s->ops;
			vrx_backend_ops_t        failure = *ops;
			failure.wait                     = table_wait_failed;
			s->ops                           = &failure;
			assert(!vrx_graph_begin(r, color).worker && s->pending[slot] && s->slot == slot);
			s->ops = ops;
		}
		if (frame == 6) {
			assert(vrx_renderer_release_buffer(r, a));
			generations[0] = 8;
			assert(vrx_renderer_table(r, &desc, models, &a) && a.id != stale.id);
			models[12] = 12;
		}
		vrx_encoder_t e = vrx_graph_begin(r, color);
		assert(e.worker);
		if (frame >= 5)
			assert(!vrx_graph_table(e, 9, stale, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_texture(e, 4, m.views[0]));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .observable = true, .color = {.output = 5, .clear = {0, 0, 1, 1}}}));
		if (frame == 6)
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 2, .observable = true, .color = {.load = VRX_LOAD, .input = 5, .output = 7}}));
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, frame == 6 ? 7 : 5));
		float    *v   = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
		uint16_t *idx = vrx_graph_alloc(e, 2, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
		assert(v && idx);
		memcpy(v, (float[]){0, 1, 1, 1, 2, 1}, 24);
		memcpy(idx, (uint16_t[]){0, 1, 2}, 6);
		if (packed) {
			void *data = vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, desc.layout});
			assert(data);
			memcpy(data, models, sizeof models);
		} else {
			if (frame == 6)
				assert(vrx_graph_update_table(e, &(vrx_table_update_t){.table = a, .output = 3, .prior = 8, .staging = 9, .first = 3, .count = 4, .page = 1, .revision = 5, .edited = (uint64_t[]){4, 0, 0, 0}, .records = models}));
			else
				assert(vrx_graph_table(e, 3, a, VRX_IMPORTED_INITIALIZED));
			assert(vrx_graph_table(e, 6, b, VRX_IMPORTED_INITIALIZED));
		}
		for (int i = 1; i >= 0; i--) {
			bool second = i && split;
			assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
			                                 .bindings       = {.pipeline = draw.pipeline, .material = draw.material, .sequence = 42 + i, .flags = frame == 6 && i ? VRX_SIDE_EFFECT : 0, .samples = (vrx_version_id_t[]){4, 4}, .sample_count = 2},
			                                 .id             = frame == 6 && i ? 2 : 1,
			                                 .mesh           = {1, 2},
			                                 .instances      = second ? 6 : 3,
			                                 .instance_range = {second ? 3u : (unsigned)i, 1},
			                                 .generation     = packed ? 0 : second                ? 9 :
			                                                                frame >= 5 || invalid ? 8 :
			                                                                                        7,
			                                 .flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE}));
		}
		if (invalid) {
			assert(!vrx_renderer_compile(r) && !vrx_renderer_compile(r) && vrx_graph_cancel(e));
			continue;
		}
		if (!vrx_renderer_compile(r)) {
			SDL_Log("Table frame %u: %s %s", frame, SDL_GetError(), vrx_logical_error());
			abort();
		}
		assert(r->commands.stats.emitted_draws == (mode == VRX_COMPILE_REFERENCE || split || frame == 6 ? 2u : 1u));
		if (!packed)
			reject_payload(r, b);
		if (mode == VRX_COMPILE_REFERENCE && frame == 7)
			reject_inherited_payload(r, b);
		if (frame == 4)
			assert(vrx_renderer_release_buffer(r, a));
		assert(vrx_renderer_compile(r));
		slots |= 1u << r->backend.ring.frame_index;
		assert(vrx_renderer_submit(r));
		if (frame == 2 || frame == 3)
			continue;
		uint8_t pixels[BYTES];
		if (device)
			download_sdl(device, target, download, pixels);
		else
			test_download(&images, pixels);
		for (unsigned x = 16; x < SIDE; x += 32)
			assert(!memcmp(pixels + 4 * (32 * SIDE + x), (uint8_t[]){255, 255, 0, 255}, 4));
		if (packed)
			memcpy(reference, pixels, BYTES);
		else
			assert(!memcmp(reference, pixels, BYTES));
		if (frame >= 5)
			check_bytes(r, device, download, (vrx_buffer_slice_t){a, 0, sizeof models}, models);
	}
	assert(slots == 7 && vrx_renderer_release_buffer(r, a) && vrx_renderer_release_buffer(r, b));
}
