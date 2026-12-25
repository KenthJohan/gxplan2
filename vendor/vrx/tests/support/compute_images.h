#pragma once
#include "compute.h"
#include "plan_inputs.h"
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

static vrx_execution_plan_t *overwrite_plan(bool copy)
{
	vrx_version_t versions[] = {
	plan_buffer(1, 1, 256, VRX_IMPORTED_INITIALIZED), plan_buffer(10, 2, 128, VRX_PRODUCED), plan_buffer(2, 2, 128, VRX_PRODUCED),
	plan_image(3, 3, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED), plan_image(11, 4, VRX_PRODUCED),
	plan_buffer(5, 5, 48, VRX_IMPORTED_INITIALIZED), plan_buffer(6, 6, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(7, 7, 128, VRX_IMPORTED_INITIALIZED), plan_buffer(8, 7, 128, VRX_PRODUCED), plan_buffer(9, 7, 128, VRX_PRODUCED)};
	versions[2].previous              = 10;
	versions[9].previous              = 7;
	versions[10].previous             = 8;
	const vrx_plan_buffer_t  rules[]  = {{5, {0, 8, 4}, 0}, {6, {0, 2, 2}, 0}, {7, {1, 64, 64}, 0}, {8, {1, 64, 64}, 0}, {9, {1, 64, 64}, 0}};
	const vrx_attachment_t   colors[] = {plan_color(0, 4), plan_color(4, 11)};
	const vrx_render_group_t render[] = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	vrx_access_t             before[] = {plan_read(5, VRX_ACCESS_VERTEX), plan_read(6, VRX_ACCESS_INDEX), plan_read(8, VRX_ACCESS_STORAGE), plan_read(3, VRX_ACCESS_SAMPLED)};
	vrx_access_t             after[]  = {plan_read(5, VRX_ACCESS_VERTEX), plan_read(3, VRX_ACCESS_SAMPLED)};
	before[0].range                   = plan_range(0, 24);
	after[0].range                    = plan_range(24, 24);
	vrx_access_t zero[]               = {plan_device(1, copy, VRX_READ), plan_device(9, copy, VRX_WRITE)};
	vrx_access_t load[]               = {plan_device(2, false, VRX_READ), plan_device(8, false, VRX_WRITE)};
	vrx_access_t update[]             = {plan_device(1, false, VRX_READ), plan_device(2, false, VRX_WRITE)};
	vrx_access_t effect[]             = {plan_device(1, false, VRX_READ), plan_device(10, false, VRX_WRITE)};
	zero[0].range = effect[0].range = plan_range(128, 128);
	update[0].range                 = plan_range(0, 128);
	const vrx_work_t work[]         = {
    {.id = 8, .render = render, .accesses = before, .access_count = 4},
    {.id = 12, .render = render + 1, .accesses = after, .access_count = 2},
    {.id = 1, .kind = copy ? VRX_WORK_COPY : VRX_WORK_COMPUTE, .accesses = zero, .access_count = 2},
    {.id = 4, .kind = VRX_WORK_COMPUTE, .accesses = load, .access_count = 2},
    {.id = 9, .kind = VRX_WORK_COMPUTE, .accesses = update, .access_count = 2},
    {.id = 11, .kind = VRX_WORK_COMPUTE, .accesses = effect, .access_count = 2, .observable = true}};
	const vrx_logical_phase_t phase   = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
	const vrx_logical_pass_t  pass    = {1, &phase, 1};
	const vrx_edge_t          edge    = {1, 12};
	const vrx_root_t          roots[] = {{VRX_ROOT_EXPORT, 11}, {VRX_ROOT_READBACK, 9}};
	const vrx_root_set_t      set     = {roots, 2};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = SDL_arraysize(versions), .buffers = rules, .buffer_count = SDL_arraysize(rules), .work = work, .work_count = SDL_arraysize(work), .passes = &pass, .pass_count = 1, .edges = &edge, .edge_count = 1, .choices = &set, .choice_count = 1});
}

/* A rejected list must never reach the native queue, even temporarily. */
static vrx_submission_t unexpected_submit(const vrx_backend_t *backend, const vrx_validated_frame_t *frame)
{
	(void)backend;
	(void)frame;
	abort();
}

static void reject_overwrite(vrx_renderer_t *r, const uint8_t *bytes, size_t size)
{
	vrx_backend_state_t     *state  = r->backend.state;
	const vrx_backend_ops_t *native = state->ops;
	vrx_backend_ops_t        ops    = *native;
	ops.submit                      = unexpected_submit;
	state->ops                      = &ops;
	vrx_t2cmd_list_t saved          = r->commands;
	r->commands.buffer              = bytes;
	r->commands.head                = size;
	uint8_t *mapping                = r->backend.ring.mapped_base;
	unsigned slot                   = state->slot;
	assert(mapping && !vrx_renderer_submit(r) && r->backend.outcome == VRX_FRAME_FAILED);
	assert(r->backend.ring.mapped_base == mapping && state->slot == slot && !state->pending[slot]);
	r->commands = saved;
	state->ops  = native;
}

/* Exchange only the two draw bodies. Copy the intervening pass boundaries
 * and overwrite verbatim, even when the binding sequences differ in size. */
static void reject_exchange(vrx_renderer_t *r, vrx_t2op_t overwrite)
{
	vrx_t2cmd_list_t *list  = &r->commands;
	const uint8_t    *bytes = list->buffer;
	size_t            start[2], end[2], work[2], offsets[2];
	unsigned          bindings = 0;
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
			work[groups]  = pos + offsetof(vrx_t2cmd_graph_pass_t, work);
			start[groups] = pos + size;
		} else if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
			assert(groups < 2 && bindings++ == groups);
			offsets[groups] = pos + offsetof(vrx_t2cmd_bind_buffer_t, slice.byte_offset);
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
	assert(groups == 2 && writes == 1 && bindings == 2);
	uint8_t *swapped = malloc(list->head);
	assert(swapped);
	size_t first = end[0] - start[0], second = end[1] - start[1];
	memcpy(swapped, bytes, start[0]);
	memcpy(swapped + start[0], bytes + start[1], second);
	memcpy(swapped + start[0] + second, bytes + end[0], start[1] - end[0]);
	memcpy(swapped + end[1] - first, bytes + start[0], first);
	memcpy(swapped + end[1], bytes + end[1], list->head - end[1]);
	reject_overwrite(r, swapped, list->head);
	/* Separately exchange the work IDs and just the two valid offsets.
	 * Both slices still cover three complete vertices in the same upload. */
	for (unsigned test = 0; test < 2; ++test) {
		const size_t *field = test ? offsets : work;
		memcpy(swapped, bytes, list->head);
		assert(memcmp(bytes + field[0], bytes + field[1], 4));
		memcpy(swapped + field[0], bytes + field[1], 4);
		memcpy(swapped + field[1], bytes + field[0], 4);
		reject_overwrite(r, swapped, list->head);
		if (test)
			assert(strstr(SDL_GetError(), "graph draw selection"));
	}
	free(swapped);
}

/* The indexed row needs version 8. Replace both matrices with zeros for
 * version 9, then load the color and draw a separate row with no storage. */
static void overwrite_frame(vrx_renderer_t *r, vrx_render_draw_t draw, vrx_pipeline_handle_t array,
SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
vrx_compute_handle_t pipeline, bool copy, bool exchange, vrx_execution_plan_t *plan, uint8_t pixels[BYTES])
{
	float               models[64] = {[0] = 1, [5] = 1, [16] = 2, [21] = 1};
	vrx_buffer_handle_t input, temp;
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){sizeof(models), VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, models, &input));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){128, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, NULL, &temp));
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, draw.material, &red_pair));
	vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_encoder_t      e     = plan ? vrx_plan_begin(r, plan, 0, color) : vrx_graph_begin(r, color);
	assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){input, 0, sizeof(models)}, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_buffer(e, 10, (vrx_buffer_slice_t){temp, 0, 128}, VRX_PRODUCED));
	assert(vrx_graph_texture(e, 3, red_pair.views[0]));
	if (!plan) {
		assert(vrx_graph_replace(e, 2, 10));
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 11) && vrx_graph_root(e, VRX_ROOT_READBACK, 9));
		assert(vrx_graph_edge(e, 1, 12));
		const vrx_logical_phase_t phase = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
		assert(vrx_graph_pass(e, (vrx_logical_pass_t){1, &phase, 1}));
	}
	float    *vertices = vrx_graph_alloc(e, 5, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 6, {0, 8, 4}});
	uint16_t *indices  = vrx_graph_alloc(e, 6, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
	void     *m        = vrx_graph_alloc(e, 7, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}});
	assert(vertices && indices && m);
	memcpy(vertices, (float[]){0, 0, 1, 0, 2, 0, 0, 1, 1, 1, 2, 1}, 48);
	memcpy(indices, (uint16_t[]){0, 1, 2}, 6);
	memset(m, 0x55, 128);
	vrx_graph_bindings_t bindings = {.pipeline = draw.pipeline, .material = draw.material, .samples = (vrx_version_id_t[]){3, 3}, .sample_count = 2};
	assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 8, .bindings = bindings, .mesh = {5, 6}, .vertex_range.count = 3, .instances = 8, .color = plan ? (vrx_graph_color_t){0} : (vrx_graph_color_t){.output = 4, .clear = {0, 0, 1, 1}}}));
	bindings.pipeline = array;
	bindings.sequence = 1;
	assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 12, .bindings = bindings, .vertices = 5, .vertex_range = {3, 3}, .model = {[5] = 1}, .instance_count = 2, .color = plan ? (vrx_graph_color_t){0} : (vrx_graph_color_t){.load = VRX_LOAD, .input = 4, .output = 11}}));
	if (plan) {
		vrx_dispatch_t dispatch = {pipeline, {32, 1, 1}};
		if (!copy)
			assert(vrx_plan_dispatch(e, 1, dispatch));
		assert(vrx_plan_dispatch(e, 4, dispatch) && vrx_plan_dispatch(e, 9, dispatch) && vrx_plan_dispatch(e, 11, dispatch));
	} else {
		assert(vrx_graph_replace(e, 8, 7) && vrx_graph_replace(e, 9, 8));
		if (copy)
			assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 9, .read = {128, 128}}));
		else
			assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 1, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {1}, .read_ranges = {{128, 128}}, .writes = {9}}));
		assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 4, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {2}, .writes = {8}}));
		assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 9, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {1}, .read_ranges = {{0, 128}}, .writes = {2}}));
		assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 11, .pipeline = pipeline, .groups = {32, 1, 1}, .reads = {1}, .read_ranges = {{128, 128}}, .writes = {10}, .observable = true}));
	}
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

/* Both groups bind the same three vertices. The overwrite changes only
 * their row, so neither the address nor the final bytes identify a draw. */
static vrx_execution_plan_t *array_overwrite_plan(bool copy)
{
	vrx_version_t versions[]           = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 1, 24, VRX_PRODUCED),
	          plan_buffer(3, 3, 24, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_IMPORTED_INITIALIZED),
	          plan_image(5, 5, VRX_PRODUCED), plan_image(6, 5, VRX_PRODUCED)};
	versions[1].previous               = 1;
	const vrx_plan_buffer_t   rules[]  = {{1, {0, 8, 4}, 0}, {2, {0, 8, 4}, 0}};
	const vrx_attachment_t    colors[] = {plan_color(0, 5), plan_color(5, 6)};
	const vrx_render_group_t  render[] = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	const vrx_access_t        before[] = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(4, VRX_ACCESS_SAMPLED)};
	const vrx_access_t        after[]  = {plan_read(2, VRX_ACCESS_VERTEX), plan_read(4, VRX_ACCESS_SAMPLED)};
	const vrx_access_t        write[]  = {plan_device(3, copy, VRX_READ), plan_device(2, copy, VRX_WRITE)};
	const vrx_work_t          work[]   = {{.id = 8, .render = render, .accesses = before, .access_count = 2},
	           {.id = 12, .render = render + 1, .accesses = after, .access_count = 2},
	           {.id = 1, .kind = copy ? VRX_WORK_COPY : VRX_WORK_COMPUTE, .accesses = write, .access_count = 2}};
	const vrx_logical_phase_t phase    = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
	const vrx_logical_pass_t  pass     = {1, &phase, 1};
	const vrx_root_t          roots[]  = {{VRX_ROOT_EXPORT, 6}, {VRX_ROOT_READBACK, 2}};
	const vrx_root_set_t      set      = {roots, 2};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = SDL_arraysize(versions), .buffers = rules, .buffer_count = SDL_arraysize(rules), .work = work, .work_count = SDL_arraysize(work), .passes = &pass, .pass_count = 1, .choices = &set, .choice_count = 1});
}

static void reject_models(vrx_renderer_t *r, bool copy, bool repeated)
{
	const vrx_t2cmd_list_t *list  = &r->commands;
	const uint8_t          *bytes = list->buffer;
	size_t                  pushes[3];
	unsigned                models = 0, draws = 0, groups = 0, writes = 0, bindings = 0;
	vrx_t2cmd_bind_buffer_t vertex = {0};
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, bytes + pos, sizeof op);
		size_t size = vrx_t2_op_size(op);
		assert(size && size <= list->head - pos);
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_graph_pass_t pass;
			memcpy(&pass, bytes + pos, sizeof pass);
			assert(groups < 2 && pass.work == (groups ? 12u : 8u) && writes == groups);
		} else if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t cmd;
			memcpy(&cmd, bytes + pos, sizeof cmd);
			assert(bindings++ == groups && cmd.element_size == 8);
			if (groups)
				assert(cmd.slice.buffer.id == vertex.slice.buffer.id && cmd.slice.byte_offset == vertex.slice.byte_offset && cmd.slice.byte_size == vertex.slice.byte_size);
			vertex = cmd;
		} else if (op == VRX_T2OP_PUSH_MODEL_MATRIX) {
			assert(models < SDL_arraysize(pushes));
			pushes[models++] = pos;
		} else if (op == VRX_T2OP_DRAW_ARRAY) {
			++draws;
			/* The third draw of the long group must inherit the second push. */
			assert(models == draws - (repeated && draws >= 3));
		} else if (op == VRX_T2OP_END_RENDER_PASS) {
			assert(draws == groups + (repeated ? 3u : 1u));
			++groups;
		} else if (op == VRX_T2OP_DISPATCH || op == VRX_T2OP_COPY_BUFFER) {
			assert(groups == 1 && op == (copy ? VRX_T2OP_COPY_BUFFER : VRX_T2OP_DISPATCH));
			++writes;
		}
		pos += size;
	}
	assert(groups == 2 && writes == 1 && bindings == 2 && models == 2u + repeated);
	uint8_t *changed = malloc(list->head);
	assert(changed);
	if (repeated) {
		/* Delete the update, leaving a valid but stale matrix in effect. */
		size_t skip = pushes[1] + sizeof(vrx_t2cmd_model_matrix_t);
		memcpy(changed, bytes, pushes[1]);
		memcpy(changed + pushes[1], bytes + skip, list->head - skip);
		reject_overwrite(r, changed, list->head - sizeof(vrx_t2cmd_model_matrix_t));
	} else {
		size_t a = pushes[0] + offsetof(vrx_t2cmd_model_matrix_t, matrix);
		size_t b = pushes[1] + offsetof(vrx_t2cmd_model_matrix_t, matrix);
		size_t n = sizeof(float[16]);
		assert(memcmp(bytes + a, bytes + b, n));
		memcpy(changed, bytes, list->head);
		memcpy(changed + a, bytes + b, n);
		memcpy(changed + b, bytes + a, n);
		reject_overwrite(r, changed, list->head);
	}
	assert(strstr(SDL_GetError(), "graph array model matrix"));
	free(changed);
}

static void array_overwrite(vrx_renderer_t *r, vrx_graph_bindings_t bindings, vrx_compute_handle_t pipeline,
SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, bool copy)
{
	const float           rows[][6] = {{0, 0, 1, 0, 2, 0}, {0, 1, 1, 1, 2, 1}};
	vrx_execution_plan_t *plan      = array_overwrite_plan(copy);
	assert(plan);
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, bindings.material, &red_pair));
	uint8_t reference[BYTES];
	for (unsigned i = 0; i < 8; ++i) {
		bool                corrupt = i & 1, repeated = i & 2, reuse = i & 4;
		vrx_buffer_handle_t vertices, source;
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24, VRX_BUFFER_VERTEX | VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, rows[0], &vertices));
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, rows[1], &source));
		vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
		vrx_encoder_t      e     = reuse ? vrx_plan_begin(r, plan, 0, color) : vrx_graph_begin(r, color);
		assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = vertices, .count = 3, .stride = 8, .origin = VRX_IMPORTED_INITIALIZED}));
		assert(vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){source, 0, 24}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_texture(e, 4, red_pair.views[0]));
		if (reuse) {
			if (!copy)
				assert(vrx_plan_dispatch(e, 1, (vrx_dispatch_t){pipeline, {6, 1, 1}}));
		} else {
			assert(vrx_graph_replace(e, 2, 1));
			if (copy)
				assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 3, .destination = 2}));
			else
				assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 1, .pipeline = pipeline, .groups = {6, 1, 1}, .reads = {3}, .writes = {2}}));
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 8, .color = {.output = 5, .clear = {0, 0, 1, 1}}}));
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 12, .color = {.load = VRX_LOAD, .input = 5, .output = 6}}));
			const vrx_logical_phase_t phase = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
			assert(vrx_graph_pass(e, (vrx_logical_pass_t){1, &phase, 1}));
			assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 6) && vrx_graph_root(e, VRX_ROOT_READBACK, 2));
		}
		vrx_graph_array_t draw = {.id = 8, .bindings = bindings, .vertices = 1, .model = VRX_IDENTITY_MATRIX, .instance_count = 2};
		if (repeated) {
			draw.model[5] = 2;
			assert(vrx_graph_draw_array(e, &draw));
			draw.model[5] = 1;
			++draw.bindings.sequence;
			assert(vrx_graph_draw_array(e, &draw));
			++draw.bindings.sequence;
		}
		assert(vrx_graph_draw_array(e, &draw));
		draw.id       = 12;
		draw.vertices = 2;
		draw.model[5] = 2;
		++draw.bindings.sequence;
		assert(vrx_graph_draw_array(e, &draw));
		assert(vrx_renderer_compile(r));
		if (corrupt)
			reject_models(r, copy, repeated);
		assert(vrx_renderer_submit(r));
		check_bytes(r, device, download, (vrx_buffer_slice_t){vertices, 0, 24}, rows[1]);
		uint8_t pixels[BYTES];
		if (device)
			download_sdl(device, target, download, pixels);
		else
			test_download(&images, pixels);
		if (!i) {
			/* The ID shader makes row zero yellow and row one red. */
			memcpy(reference, expected, BYTES);
			for (unsigned p = 0; p < SIDE * 22; ++p)
				memcpy(reference + 4 * p, (uint8_t[]){0, 0, 255, 255}, 4);
			for (unsigned p = SIDE * 22; p < SIDE * 42; ++p)
				reference[4 * p + 1] = 0;
		}
		assert(!memcmp(reference, pixels, BYTES));
		assert(vrx_renderer_release_buffer(r, vertices) && vrx_renderer_release_buffer(r, source));
	}
	vrx_plan_release(plan);
}

static void compute_images(vrx_renderer_t *r, vrx_render_draw_t draw, vrx_pipeline_handle_t array,
SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	for (unsigned copy = 0; copy < 2; ++copy) {
		uint8_t               control[BYTES], restored[BYTES];
		vrx_execution_plan_t *plan = overwrite_plan(copy);
		assert(plan);
		for (unsigned i = 0; i < 4; ++i) {
			vrx_compute_handle_t pipeline;
			assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){buffer_code, sizeof(buffer_code), 1, 1}, &pipeline));
			if (!i) {
				if (!copy)
					compute_updates(r, device, download, pipeline);
				array_overwrite(r, (vrx_graph_bindings_t){.pipeline = array, .material = draw.material, .samples = (vrx_version_id_t[]){4, 4}, .sample_count = 2}, pipeline, device, target, download, copy);
			}
			overwrite_frame(r, draw, array, device, target, download, pipeline, copy, i % 2, i >= 2 ? plan : NULL, i ? restored : control);
			if (i)
				assert(!memcmp(control, restored, BYTES));
		}
		vrx_plan_release(plan);
	}
}
