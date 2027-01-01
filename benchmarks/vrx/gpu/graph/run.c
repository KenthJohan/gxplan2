#include "device.h"
#include <inttypes.h>
#include <stdio.h>

enum { PRODUCERS = 128,
	VIEWS        = 4 };
typedef struct {
	const char       *name;
	unsigned          draws, writers, views, live;
	bool              indexed, explicit, shuffled, hidden, effects, chain;
	vrx_phase_order_t order;
} scene_t;

static const scene_t scenes[] = {
#if defined(VRX_BENCH_PASSES) || defined(VRX_AUDIT_PASSES)
{.name = "chain", .draws = 3, .writers = 1, .views = 3, .live = 3, .indexed = true, .chain = true},
{.name = "many", .draws = 768, .writers = 1, .views = 3, .live = 3, .indexed = true, .chain = true},
{.name = "cut", .draws = 3, .writers = 1, .views = 3, .live = 3, .indexed = true, .chain = true, .effects = true},
#endif
#ifndef VRX_AUDIT_PASSES
{.name = "reads", .draws = 100000, .writers = 1, .views = 1, .live = 1},
{.name = "small", .draws = 1, .writers = 1, .views = 1, .live = 1},
{.name = "hidden", .draws = 1, .writers = 1, .views = 1, .live = 1, .hidden = true},
{.name = "unique", .draws = PRODUCERS, .writers = PRODUCERS, .views = 1, .live = 1},
{.name = "resident", .draws = 10000, .views = 1, .live = 1, .indexed = true},
{.name = "explicit", .draws = 10000, .views = 1, .live = 1, .indexed = true, .explicit = true},
{.name = "dense", .draws = 10000, .views = 1, .live = 1, .indexed = true, .shuffled = true, .order = VRX_PHASE_UNORDERED},
{.name = "sparse", .draws = 10000, .views = 1, .live = 1, .indexed = true, .shuffled = true, .order = VRX_PHASE_BACK_TO_FRONT},
{.name = "effects", .draws = 4, .views = 4, .live = 4, .indexed = true, .effects = true, .order = VRX_PHASE_OPAQUE},
{.name = "views", .draws = 1024, .writers = 4, .views = 4, .live = 4, .indexed = true},
{.name = "half", .draws = 1024, .writers = 4, .views = 4, .live = 2, .indexed = true},
{.name = "quarter", .draws = 1024, .writers = 4, .views = 4, .live = 1, .indexed = true},
{.name = "shared", .draws = 1024, .writers = 1, .views = 4, .live = 4, .indexed = true},
#endif
};

static const float        points[6] = {-.125f, -.125f, .125f, -.125f, 0, .125f};
static vrx_texture_view_t target_view;

#include "definition.h"

static vrx_execution_plan_t *selected;

static void record(scene_t s, float camera)
{
	unsigned               per        = s.draws / s.views;
	vrx_geometry_t         mesh       = {.vertices = {vertices, 0, 24}, .vertex_stride = 8, .indices = {indices, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3};
	const vrx_allocation_t array_desc = {VRX_ALLOC_INSTANCE, s.draws, {1, 64, 64}};
	vrx_gring_slice_t      models     = {0};
	vrx_encoder_t          e;
	float                 *m = NULL;
	if (s.explicit) {
		vrx_phase_desc_t phase = {s.order};
		vrx_pass_desc_t  pass  = {.color = {.clear = {0, 0, 1, 1}}, .phases = &phase, .phase_count = 1};
		assert(vrx_renderer_begin(r, &(vrx_frame_desc_t){&pass, 1}));
		e = vrx_renderer_encoder(r, 0);
		assert(vrx_renderer_alloc(r, &array_desc, &models));
		m = models.cpu_ptr;
	} else {
		assert(selected ? vrx_renderer_begin_plan(r, selected, 0, target_view) : vrx_renderer_begin_graph(r, target_view));
		e = vrx_renderer_encoder(r, 0);
		if (s.indexed) {
			m = vrx_graph_alloc(e, MODELS, &array_desc);
			assert(m);
			if (s.writers) {
				assert(vrx_graph_indices(e, INDICES, mesh.indices, VRX_INDEX_U16, VRX_IMPORTED_INITIALIZED));
			} else
				assert(vrx_graph_mesh(e, (vrx_mesh_t){VERTICES, INDICES}, &mesh));
		}
		for (unsigned i = 0; i < s.writers; i++)
			assert(vrx_graph_vertices(e, VERTICES + i, &(vrx_vertex_range_t){.buffer = generated, .offset = 24 * i, .count = 3, .stride = 8}));
		if (!selected)
			for (unsigned i = 0; i < s.views; i++) {
				bool load = s.chain && i;
				assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = i + 1, .color = {.output = COLORS + i, .input = load ? COLORS + i - 1 : 0, .load = load ? VRX_LOAD : VRX_CLEAR, .clear = {0, 0, 1, 1}}, .order = s.order, .observable = observable(s, i)}));
				if (i)
					assert(vrx_graph_edge(e, i, i + 1));
			}
		if (!selected && s.chain)
			assert(vrx_graph_root(e, VRX_ROOT_EXPORT, COLORS + s.views - 1));
	}
	if (s.indexed) {
		memset(m, 0, s.draws * 64);
		for (unsigned i = 0; i < s.draws; i++) {
			m[i * 16]      = 1;
			m[i * 16 + 12] = ((int)(i % 5) - 2) * .25f;
		}
	}
	for (unsigned k = 0; k < s.draws; k++) {
		unsigned i = s.shuffled ? (k * 7919 + 71) % s.draws : k, view = i / per;
		unsigned writer = s.writers == PRODUCERS ? i : s.writers > 1 ? view :
		                                                               0;
		unsigned flags  = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE;
		if (s.explicit) {
			vrx_buffer_slice_t matrix = models.destination;
			matrix.byte_offset += 64 * i;
			matrix.byte_size = 64;
			assert(vrx_render_indexed(e, (vrx_render_draw_t){.pipeline = indexed, .material = materials[0], .sequence = i},
			&(vrx_gcmd_indexed_t){mesh, matrix, 1, flags, models.instance_owner}));
			continue;
		}
		vrx_graph_bindings_t bindings = {.pipeline = s.indexed ? indexed : array, .material = materials[s.shuffled && (i & 1)], .sequence = i, .flags = s.shuffled && !i ? VRX_BOUNDARY_BEFORE : 0};
		if (s.effects)
			bindings.flags = i == 1 ? VRX_SIDE_EFFECT : VRX_BOUNDARY_BEFORE;
		if (s.order == VRX_PHASE_BACK_TO_FRONT) {
			bindings.sequence = i * 100003;
			bindings.depth    = (i * 67) % 37;
		}
		if (s.indexed)
			assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = view + 1, .bindings = bindings, .mesh = {VERTICES + writer, INDICES}, .instances = MODELS, .instance_range = {i, 1}, .flags = flags}));
		else
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = view + 1, .bindings = bindings, .vertices = VERTICES + writer, .model = {1}}));
	}
	// Consumers precede their dispatches and entry uploads, even in dead views.
	for (unsigned i = 0; i < s.writers; i++) {
		float *data = vrx_graph_alloc(e, INPUTS + i, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 32, 4}});
		assert(data);
		memcpy(data, points, sizeof(points));
		data[6] = 0;
		data[7] = camera;
		if (selected)
			assert(vrx_plan_dispatch(e, s.views + 1 + i, (vrx_dispatch_t){compute, {6, 1, 1}}));
		else
			assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = s.views + 1 + i, .pipeline = compute, .groups = {6, 1, 1}, .reads = {INPUTS + i}, .writes = {VERTICES + i}}));
	}
}

static void verify_output(scene_t s, float camera)
{
	uint8_t pixels[BYTES];
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download(&images, pixels);
	unsigned green = 0;
	for (unsigned i = 0; i < BYTES; i += 4) {
		assert(!pixels[i] && pixels[i + 3] == 255 && (pixels[i + 1] == 0 || pixels[i + 1] == 255) && pixels[i + 1] + pixels[i + 2] == 255);
		green += pixels[i + 1] != 0;
	}
	assert(green == (s.chain && s.draws == 3 ? 96u : s.hidden                ? 0u :
	                                                 s.indexed && !s.effects ? 160u :
	                                                                           32u));
	if (s.writers) {
		float    expected[PRODUCERS][6];
		unsigned n = vrx_renderer_stats(r).compile.dispatches;
		for (unsigned i = 0; i < n; i++)
			for (unsigned j = 0; j < 6; ++j)
				expected[i][j] = s.hidden ? 0 : points[j] - ((j & 1) ? 0 : camera);
		check_bytes(r, device, download, (vrx_buffer_slice_t){generated, 0, n * sizeof(points)}, expected);
	}
	FILE *out = fopen(s.name, "wb");
	assert(out && fwrite(pixels, BYTES, 1, out) == 1 && !fclose(out));
}

#include "audit.h"

/* Start every scene at the same camera, independent of slot history. */
static float camera(scene_t s, unsigned index)
{
	return s.hidden ? 2 : (index & 1 ? -.125f : .125f);
}

static void frame(scene_t s, unsigned index)
{
	record(s, camera(s, index));
	reference(s);
	if (!vrx_renderer_compile(r)) {
		fprintf(stderr, "%s: %s %s\n", s.name, vrx_logical_error(), SDL_GetError());
		abort();
	}
	inspect(s);
	assert(vrx_renderer_submit(r));
	vrx_renderer_stats_t stats = vrx_renderer_stats(r);
	assert(stats.outcome == VRX_FRAME_SUBMITTED && stats.compile.input_draws == s.draws);
	assert(stats.compile.instances == s.draws * s.live / s.views);
	assert(stats.compile.dispatches == (s.views > 1 && s.writers == s.views ? s.live : s.writers));
	unsigned passes = s.live;
#ifndef VRX_SEPARATE_PASSES
	if (s.chain && !s.effects)
		passes = 1;
#endif
	assert(stats.compile.render_groups == (s.explicit ? 0 : s.live));
	assert(stats.compile.render_passes == passes && r->backend.ring.uploads->render_count == passes);
	assert(stats.compile.attachment_loads == (s.chain ? passes - 1 : 0) && stats.compile.attachment_stores == passes);
}

int main(int argc, char **argv)
{
	assert(argc == 3 || (argc == 4 && !strcmp(argv[3], "plan")));
	bool native = !strcmp(argv[1], "vulkan");
	assert(native || !strcmp(argv[1], "sdl"));
	vrx_compile_mode_t mode = atoi(argv[2]);
	open_device(native, mode, points);
	printf("scene,accesses,live_pairs,live,removed,entry_B,records_B,regions,transfer_B,draws,dispatches,t1_B,t2_B,compiler_B,graph_capacity_B,span_capacity_B");
	puts("");

	target_view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	if (argc == 4)
		reserve_generations();
	for (unsigned j = 0; j < SDL_arraysize(scenes); j++) {
		scene_t s = scenes[j];
		if (argc == 4 && !s.explicit)
			selected = scene_definition(s);
		transfers = regions = 0;
		frame(s, 0);
		readback(s);
		verify_output(s, camera(s, 0));
		vrx_plan_release(selected);
		selected = NULL;
	}
	assert(!pending_generations);
	retire();
	close_device();
}
