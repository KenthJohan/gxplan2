#pragma once
#include "visibility.h"

/* Wrap the linked VRX code, leaving driver allocations outside this test. */
static _Thread_local bool recording_visibility;

extern void *__real_malloc(size_t);
extern void *__real_calloc(size_t, size_t);
extern void *__real_realloc(void *, size_t);

void *__wrap_malloc(size_t n)
{
	assert(!recording_visibility);
	return __real_malloc(n);
}

void *__wrap_calloc(size_t n, size_t size)
{
	assert(!recording_visibility);
	return __real_calloc(n, size);
}

void *__wrap_realloc(void *ptr, size_t n)
{
	assert(!recording_visibility);
	return __real_realloc(ptr, n);
}

static void check_visibility_schedule(Visibility *s)
{
	for (unsigned invalid = 1; invalid <= 10; invalid++)
		assert(!visibility_plan(s, invalid));
	vrx_plan_frame_t   frame = vrx_plan_frame_acquire(s->plan, 0);
	const vrx_graph_t *g     = frame.schedule->graph;
	assert(g->live_count == 6u + 2 * s->hierarchical);
	uint32_t readers = (1u << VRX_STAGE_INDIRECT) | (1u << VRX_STAGE_VERTEX);
	unsigned raw = 0, war = 0, waw = 0, scans = 0;
	for (size_t i = 0; i < g->dependency_count; i++) {
		vrx_dependency_t d    = g->dependencies[i];
		vrx_plan_sync_t  sync = frame.schedule->sync[i];
		if (s->hierarchical && d.before >= CLASSIFY && d.before < COMPACT && d.after == d.before + 2) {
			assert((d.reasons & VRX_DEP_RAW) && (sync.source & sync.destination & (1u << VRX_STAGE_COMPUTE)));
			scans++;
		}
		if (d.before >= COMPACT && d.before < RENDER_VIEW && d.after == d.before + 2) {
			assert((d.reasons & VRX_DEP_RAW) && (sync.destination & readers) == readers && (sync.source & (1u << VRX_STAGE_COMPUTE)));
			raw++;
		}
		if (d.before == RENDER_VIEW && d.after == COMPACT + 1) {
			assert((d.reasons & VRX_DEP_WAR) && (sync.source & readers) == readers && (sync.destination & (1u << VRX_STAGE_COMPUTE)));
			war++;
		}
		if (d.before == COMPACT && d.after == COMPACT + 1 && (d.reasons & VRX_DEP_WAW))
			waw++;
	}
	assert(scans == 4u * s->hierarchical);
	assert(raw == 2 && war == s->reuse && waw == s->reuse);
	vrx_plan_frame_release(&frame);
}

static void reject_visibility(vrx_renderer_t *r)
{
	const vrx_t2cmd_list_t *list     = &r->commands;
	uint8_t                *copy     = malloc(list->head);
	unsigned                rejected = 0;
	assert(copy);
	for (size_t pos = 0; pos < list->head;) {
		memcpy(copy, list->buffer, list->head);
		uint32_t op;
		memcpy(&op, copy + pos, 4);
		switch (op) {
		case VRX_T2OP_DISPATCH:
			copy[pos + offsetof(vrx_t2cmd_dispatch_t, buffers[0].byte_offset)] ^= 16;
			break;
		case VRX_T2OP_DRAW_INDEXED_RUN: {
			const size_t fields[] = {offsetof(vrx_t2cmd_run_t, fetch.offset), offsetof(vrx_t2cmd_run_t, fetch.buffer), offsetof(vrx_t2cmd_run_t, mode), offsetof(vrx_t2cmd_run_t, capacity), offsetof(vrx_t2cmd_run_t, stride), offsetof(vrx_t2cmd_run_t, count_offset)};
			for (unsigned i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
				copy[pos + fields[i]] ^= 4;
				reject_commands(r, copy, list->head);
				copy[pos + fields[i]] ^= 4;
			}
			vrx_t2cmd_run_t run;
			memcpy(&run, copy + pos, sizeof run);
			vrx_capabilities_t *caps      = &r->backend.state->caps;
			vrx_capabilities_t  saved     = *caps;
			caps->indirect_first_instance = false;
			reject_commands(r, copy, list->head);
			*caps = saved;
			if (run.mode != VRX_INDIRECT_INDIVIDUAL) {
				caps->max_indirect_draws = run.capacity - 1;
				reject_commands(r, copy, list->head);
				*caps = saved;
			}
			if (run.mode == VRX_INDIRECT_COUNTED) {
				caps->indirect_count = false;
				reject_commands(r, copy, list->head);
				*caps = saved;
			}
			copy[pos] = VRX_T2OP_DRAW_INDEXED_INDIRECT;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED_INDIRECT:
			copy[pos + offsetof(vrx_t2cmd_indirect_t, offset)] ^= 4;
			break;
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER:
			memcpy(copy + pos + offsetof(vrx_t2cmd_bind_storage_t, buffer), &r->backend.ring.uploads->buffers[VRX_FRAME_STORAGE], sizeof(vrx_buffer_handle_t));
			break;
		case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET:
			copy[pos + offsetof(vrx_t2cmd_instance_index_offset_t, index)] ^= 1;
			break;
		default:
			pos += vrx_t2_op_size(op);
			continue;
		}
		reject_commands(r, copy, list->head);
		rejected++;
		pos += vrx_t2_op_size(op);
	}
	assert(rejected == 6 + list->stats.dispatches);
	free(copy);
}

static void visibility_images(vrx_renderer_t *r, vrx_material_handle_t paint, SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, bool reuse, vrx_indirect_mode_t mode, bool hierarchical)
{
	enum { COUNT = 197,
		LIMIT    = 131,
		STEPS    = 21 };
	Candidate objects[COUNT];
	candidates(objects, COUNT, SIDE);
	vrx_material_views_t m;
	assert(vrx_renderer_material_views(r, paint, &m));
	vrx_texture_view_t color     = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_render_draw_t  draw      = {.pipeline = make_pipeline(r, !device, visibility_vertex, sizeof visibility_vertex, (vrx_layout_t){1, 64, 64}), .material = paint};
	uint32_t           max_draws = r->backend.state->caps.max_indirect_draws;
	Visibility         s         = {.views = 2, .count = COUNT, .capacity = LIMIT, .reuse = reuse, .mode = mode, .commands = mode ? 3 : 0, .compact_empty = mode == VRX_INDIRECT_COUNTED, .width = 64, .meshes = 1, .hierarchical = hierarchical};
	visibility_buffers(&s, r);
	s.plan = visibility_plan(&s, 0);
	assert(s.plan);
	visibility_setup(&s, r, classify_code, sizeof classify_code);
	if (mode)
		for (unsigned i = 0; i < COUNT; i++)
			objects[i].m[8] = i;
	check_visibility_schedule(&s);
	unsigned seen[2][4] = {{0}};
	uint8_t  reference[STEPS][BYTES];
	/* Each GPU slot sees full -> empty -> partial -> overflow. Camera B
	 * has an independent phase, including a frame with no visible draws. */
	for (unsigned strategy = INSTANCED; strategy <= GPU_INDIRECT; strategy++) {
		bool gpu = strategy == GPU_INDIRECT;
		for (int step = gpu ? -3 : 0; step < STEPS + 3 * (int)gpu; step++) {
			bool     retire = step >= STEPS;
			uint32_t limit  = r->backend.max_instances_per_draw;
			if (step == -2)
				r->backend.max_instances_per_draw = LIMIT - 1;
			assert(gpu ? vrx_renderer_begin_plan(r, s.plan, 0, color) : vrx_renderer_begin_graph(r, color));
			vrx_encoder_t e      = vrx_renderer_encoder(r, 0);
			recording_visibility = true;
			unsigned  slot       = r->backend.ring.frame_index;
			float    *vertices   = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
			uint16_t *indices    = vrx_graph_alloc(e, 2, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
			assert(vertices && indices);
			memcpy(vertices, (float[]){-1, -1, 2, -1, -1, 2}, 24);
			memcpy(indices, (uint16_t[]){0, 1, 2}, 6);
			assert(vrx_graph_texture(e, 3, m.views[0]));
			if (!gpu)
				assert(vrx_graph_root(e, VRX_ROOT_EXPORT, VIEW_B + TARGET));
			uint32_t ids[2][COUNT], requested[2], kept[2];
			Frustum  frusta[2];
			for (int i = 1; i >= 0; i--) {
				unsigned phase = step < 0 || retire ? 0u : (unsigned)step / 3;
				unsigned state = phase >= 4 ? 1 : (phase + 2 * i) % 4;
				unsigned n     = ((unsigned[]){LIMIT, 0, 63, COUNT})[state];
				unsigned first = i ? COUNT - n : 0;
				if (mode) {
					// Three slots at the command ceiling. Exceed just the
					// instance bound, then both, then only the command bound.
					if (phase == 3 && !i)
						n = 180;
					if (phase == 4)
						n = COUNT;
					if (phase == 5)
						n = LIMIT;
					first = phase == 5 ? 63 : 0;
				}
				frusta[i]         = camera(i, first, n);
				frusta[i].draw[1] = s.width;
				frusta[i].draw[2] = s.meshes;
				frusta[i].draw[3] = mode == VRX_INDIRECT_COUNTED;
				if (state == 2)
					frusta[i].plane[3][3] = 13;
				requested[i] = visible_ids(objects, COUNT, frusta + i, ids[i]);
				kept[i]      = requested[i] > LIMIT ? LIMIT : requested[i];
				assert(state == 2 ? (requested[i] > 0 && requested[i] < n) : requested[i] == n);
				if (mode && phase == 5)
					kept[i] = 129;
				if (gpu && step >= 0)
					seen[i][state] |= 1u << slot;
				upload_candidates(e, i, objects, COUNT, frusta + i, ids[i], gpu ? 0 : kept[i]);
			}
			/* Record out of order. An ordinary draw must switch back to
			 * the host table and paint over the first visible object in B.
			 * Adding a second draw in A instead violates its isolated effect. */
			bool mixed = step == 6;
			if (mixed || step == -3) {
				unsigned view = mixed;
				assert(kept[view]);
				assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
				                                 .bindings       = {.pipeline = draw.pipeline, .material = paint, .sequence = sequence_base(view) + COUNT, .samples = (vrx_version_id_t[]){3, 3}, .sample_count = 2},
				                                 .id             = RENDER_VIEW + view,
				                                 .mesh           = {1, 2},
				                                 .instances      = view_id(view),
				                                 .instance_range = {gpu ? ids[view][0] : 0, 1},
				                                 .flags          = VRX_GCMD_INDEXED_LOGICAL_IDS}));
			}
			for (int i = 1; i >= 0; i--) {
				visibility_draw(e, draw, i, strategy, kept[i], false);
				if (gpu)
					visibility_dispatch(&s, e, slot, i, step == -1);
			}
			recording_visibility              = false;
			r->backend.max_instances_per_draw = limit;
			if (step < 0) {
				assert(!vrx_renderer_compile(r) && !vrx_renderer_compile(r) && vrx_renderer_cancel(r));
				continue;
			}
			if (!vrx_renderer_compile(r)) {
				SDL_Log("visibility %u/%d %s %s", strategy, step, SDL_GetError(), vrx_logical_error());
				abort();
			}
			if (gpu) {
				assert(r->commands.stats.emitted_draws == 2u + mixed && r->commands.stats.dispatches == 4u + 2 * hierarchical && r->commands.stats.uploads.tables == mixed);
				if (!step)
					reject_visibility(r);
				if (mode)
					r->backend.state->caps.max_indirect_draws = 3;
				if (step == STEPS + 2)
					visibility_release(&s, r);
				assert(vrx_renderer_compile(r));
			} else
				assert(r->commands.stats.emitted_draws == (unsigned)!!kept[0] + !!kept[1] + mixed);
			vrx_version_t uploads[4];
			for (unsigned j = 0; j < 4; j++)
				assert(vrx_renderer_upload_version(r, j + 2, 100 + j, uploads + j));
			assert(vrx_renderer_submit(r));
			if (retire)
				continue;
			uint8_t pixels[BYTES];
			if (device)
				download_sdl(device, target, download, pixels);
			else
				test_download(&images, pixels);
			if (mixed) {
				unsigned id = ids[1][0], cell = (SIDE / 2 - 1 - id / SIDE) * SIDE + id % SIDE;
				assert(pixels[cell * 4 + 1] == 1 + ((sequence_base(1) + COUNT) * 17 + id) % 254);
			}
			if (strategy == INSTANCED)
				memcpy(reference[step], pixels, BYTES);
			else
				assert(!memcmp(reference[step], pixels, BYTES));
			for (unsigned i = 0; i < 2; i++) {
				unsigned lit = 0;
				for (unsigned j = 0; j < SIDE * SIDE / 2; j++)
					lit += pixels[4 * (j + (1 - i) * SIDE * SIDE / 2)] != 0;
				assert(lit == kept[i]);
				if (!gpu)
					continue;
				unsigned j = 2 * (1 - i);
				check_bytes(r, device, download, uploads[j].extent.buffer, objects);
				check_bytes(r, device, download, uploads[j + 1].extent.buffer, frusta + i);
				if (mode) {
					assert(audit_run(&s, r, device, download, slot, i, uploads[j].extent.buffer, ids[i], requested[i]) == kept[i]);
				} else
					audit_visibility(&s, r, device, download, slot, i, uploads[j].extent.buffer, ids[i], requested[i]);
			}
		}
	}
	for (unsigned i = 0; i < 2; i++)
		for (unsigned j = 0; j < 4; j++)
			assert(seen[i][j] == 7);
	vrx_backend_state_t     *state   = r->backend.state;
	unsigned                 slot    = state->slot;
	const vrx_backend_ops_t *ops     = state->ops;
	vrx_backend_ops_t        failure = *ops;
	failure.wait                     = table_wait_failed;
	state->ops                       = &failure;
	assert(!vrx_renderer_begin_graph(r, color) && state->pending[slot] && state->compute.pool.counts[slot] == 2u + hierarchical);
	state->ops = ops;
	for (unsigned i = 0; i < 3; i++) {
		slot = state->slot;
		assert(state->pending[slot] && state->compute.pool.counts[slot] == 2u + hierarchical);
		assert(vrx_renderer_begin_graph(r, color));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		assert(!state->pending[slot] && !state->compute.pool.counts[slot]);
		assert(!vrx_graph_buffer(e, 1, output_range(&s, slot, 0, COMMAND), VRX_PRODUCED));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .observable = true, .color.output = 2}));
		assert(vrx_renderer_end(r));
	}
	r->backend.state->caps.max_indirect_draws = max_draws;
	assert(vrx_renderer_release_pipeline(r, draw.pipeline));
	SDL_Log("visibility %s mode=%u overwrite=%u hierarchical=%u slots=3 frames=%d mixed, retry, rejection and retirement passed", device ? "SDL" : "Vulkan", mode, reuse, hierarchical, STEPS);
}
