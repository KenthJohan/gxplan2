#include "device.h"
#include "probe.h"
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

enum { PRODUCERS = 128,
	VIEWS        = 4,
	FRAMES       = 101 };
typedef struct {
	const char       *name;
	unsigned          draws, writers, views, live;
	bool              indexed, explicit, shuffled, hidden, effects;
	vrx_phase_order_t order;
} scene_t;

static const scene_t scenes[] = {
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
{.name = "shared", .draws = 1024, .writers = 1, .views = 4, .live = 4, .indexed = true}};

static const float         points[6] = {-.125f, -.125f, .125f, -.125f, 0, .125f};
static vrx_logical_draw_t  draws[MAX_DRAWS];
static vrx_version_t       versions[2 * PRODUCERS + VIEWS + 4];
static vrx_work_t          work[PRODUCERS + VIEWS];
static vrx_access_t        uses[2 * PRODUCERS];
static vrx_logical_pass_t  passes[VIEWS];
static vrx_logical_phase_t phases[VIEWS];
static vrx_render_group_t  renders[VIEWS];
static vrx_attachment_t    colors[VIEWS];
static vrx_edge_t          edges[VIEWS];
static vrx_dispatch_t      dispatch;
static vrx_logical_desc_t  desc;
static unsigned            version_count;
static vrx_texture_view_t  target_view;

static vrx_version_id_t buffer(vrx_buffer_slice_t slice, vrx_origin_t origin)
{
	unsigned id      = ++version_count;
	versions[id - 1] = (vrx_version_t){.id = id, .origin = origin, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = slice}};
	return id;
}

static unsigned producer(const vrx_gring_slice_t *slice)
{
	unsigned id = ++version_count;
	assert(vrx_renderer_producer_version(r, slice->request, id, versions + id - 1));
	return id;
}

static void record(scene_t s, float camera)
{
	vrx_phase_desc_t phase = {s.order};
	vrx_pass_desc_t  pass  = {.color = {.clear = {0, 0, 1, 1}}, .phases = &phase, .phase_count = 1};
	if (s.explicit)
		assert(vrx_renderer_begin(r, &(vrx_frame_desc_t){&pass, 1}));
	else {
		for (unsigned i = 0; i < s.views + s.writers; i++)
			work[i] = (vrx_work_t){.id = i + 1, .kind = i < s.views ? VRX_WORK_RENDER : VRX_WORK_COMPUTE};
		desc = (vrx_logical_desc_t){.work = work, .work_count = s.views + s.writers, .passes = passes, .pass_count = s.views, .edges = edges, .edge_count = s.views - 1, .versions = versions};
		assert(vrx_renderer_begin_graph(r, &desc));
	}
	version_count       = 0;
	unsigned       per  = s.draws / s.views;
	vrx_geometry_t mesh = {.vertices = {vertices, 0, 24}, .vertex_stride = 8, .count = 3};
	if (s.indexed) {
		mesh.indices      = (vrx_buffer_slice_t){indices, 0, 6};
		mesh.index_format = VRX_INDEX_U16;
	}
	unsigned          index_id = 0, vertex_id = 0, matrices = 0;
	vrx_gring_slice_t models = {0};
	if (s.indexed) {
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, s.draws, {1, 64, 64}}, &models));
		float *m = models.cpu_ptr;
		memset(m, 0, s.draws * 64);
		for (unsigned i = 0; i < s.draws; i++) {
			m[i * 16]      = 1;
			m[i * 16 + 12] = ((int)(i % 5) - 2) * .25f;
		}
		if (!s.explicit) {
			matrices = producer(&models);
			index_id = buffer(mesh.indices, VRX_IMPORTED_INITIALIZED);
		}
	}
	if (!s.explicit) {
		if (!s.writers)
			vertex_id = buffer(mesh.vertices, VRX_IMPORTED_INITIALIZED);
		else {
			vertex_id = version_count + 1;
			for (unsigned i = 0; i < s.writers; i++)
				buffer((vrx_buffer_slice_t){generated, 24 * i, 24}, VRX_PRODUCED);
		}
		for (unsigned i = 0; i < s.views; i++) {
			unsigned id        = ++version_count;
			versions[id - 1]   = (vrx_version_t){.id = id, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = target_view}};
			colors[i]          = (vrx_attachment_t){.view = target_view, .output = id, .clear = {0, 0, 1, 1}};
			renders[i]         = (vrx_render_group_t){colors + i, 1, draws + per * i, per};
			work[i].render     = renders + i;
			work[i].observable = i < s.live;
			phases[i]          = (vrx_logical_phase_t){i + 1, s.order, &work[i].id, 1};
			passes[i]          = (vrx_logical_pass_t){i + 1, phases + i, 1};
			edges[i]           = (vrx_edge_t){i + 1, i + 2};
		}
	}
	vrx_encoder_t encoder = vrx_renderer_encoder(r, 0);
	for (unsigned k = 0; k < s.draws; k++) {
		unsigned i      = s.shuffled ? (k * 7919 + 71) % s.draws : k;
		unsigned view   = i / per;
		unsigned writer = s.writers == PRODUCERS ? i : s.writers > 1 ? view :
		                                                               0;
		if (s.writers)
			mesh.vertices = (vrx_buffer_slice_t){generated, 24 * writer, 24};
		vrx_render_draw_t d = {.pipeline = s.indexed ? indexed : array, .material = materials[s.shuffled && (i & 1)], .work = s.explicit ? 0 : view + 1, .sequence = i, .flags = s.shuffled && !i ? VRX_BOUNDARY_BEFORE : 0};
		if (s.effects)
			d.flags = i == 1 ? VRX_SIDE_EFFECT : VRX_BOUNDARY_BEFORE;
		if (s.order == VRX_PHASE_BACK_TO_FRONT) {
			d.sequence = i * 100003;
			d.depth    = (i * 67) % 37;
		}
		vrx_buffer_slice_t matrix = models.destination;
		unsigned           flags  = 0;
		if (s.indexed) {
			matrix.byte_offset += 64 * i;
			matrix.byte_size = 64;
			flags            = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE;
			assert(vrx_render_indexed(encoder, d, &(vrx_gcmd_indexed_t){mesh, matrix, 1, flags, models.instance_owner}));
		} else
			assert(vrx_render_array(encoder, d, &(vrx_gcmd_array_t){.geometry = mesh, .instance_count = 1, .model_matrix = {1}}));
		if (!s.explicit)
			draws[i] = (vrx_logical_draw_t){.geometry = mesh, .vertices = vertex_id + writer, .indices = index_id, .instance_stride = s.indexed ? 64 : 0, .instance_version = matrices, .instances = matrix, .flags = d.flags, .sequence = d.sequence, .instance_count = 1, .indexed_flags = flags, .handles = {d.pipeline, d.material}};
	}
	/* Every consumer precedes the dispatch declarations and their entry
	 * upload. Even a removed branch has its own source reservation. */
	for (unsigned i = 0; i < s.writers; i++) {
		vrx_gring_slice_t input;
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 32, 4}}, &input));
		memcpy(input.cpu_ptr, points, sizeof(points));
		float *data     = input.cpu_ptr;
		data[6]         = 0;
		data[7]         = camera;
		uses[2 * i]     = (vrx_access_t){.version = producer(&input), .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ};
		uses[2 * i + 1] = (vrx_access_t){.version = vertex_id + i, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_WRITE};
		vrx_work_t *w   = work + s.views + i;
		w->dispatch     = &dispatch;
		w->accesses     = uses + 2 * i;
		w->access_count = 2;
	}
	desc.version_count = version_count;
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
	assert(green == (s.hidden ? 0u : s.indexed && !s.effects ? 160u :
	                                                           32u));
	if (s.writers) {
		float    expected[PRODUCERS][6];
		unsigned n = vrx_renderer_stats(r).compile.dispatches;
		for (unsigned i = 0; i < n; i++)
			for (unsigned j = 0; j < 6; ++j)
				expected[i][j] = s.hidden ? 0 : points[j] - ((j & 1) ? 0 : camera);
		check_bytes(r, device, download, (vrx_buffer_slice_t){generated, 0, n * sizeof(points)}, expected);
	}
#ifdef AUDIT
	FILE *out = fopen(s.name, "wb");
	assert(out && fwrite(pixels, BYTES, 1, out) == 1 && !fclose(out));
#endif
}

#ifdef AUDIT
#include "audit.h"
#else
static uint64_t publish_start, publish_ns;
void            mark_stage(enum stage next)
{
	if (next == PUBLISH)
		publish_start = SDL_GetTicksNS();
	if (next == CLEANUP)
		publish_ns = SDL_GetTicksNS() - publish_start;
}

static uint64_t process(void)
{
	struct timespec t;
	assert(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) == 0);
	return UINT64_C(1000000000) * t.tv_sec + t.tv_nsec;
}
#endif

/* Start every scene at the same camera, independent of slot history. */
static float camera(scene_t s, unsigned index)
{
	return s.hidden ? 2 : (index & 1 ? -.125f : .125f);
}

static void frame(scene_t s, unsigned index)
{
	record(s, camera(s, index));
#ifdef AUDIT
	reference(s);
#ifndef CURRENT
	audit_begin();
#endif
#endif
	if (!vrx_renderer_compile(r)) {
		fprintf(stderr, "%s: %s %s\n", s.name, vrx_logical_error(), SDL_GetError());
		abort();
	}
#ifdef AUDIT
	inspect(s);
#endif
	assert(vrx_renderer_submit(r));
	vrx_renderer_stats_t stats = vrx_renderer_stats(r);
	assert(stats.outcome == VRX_FRAME_SUBMITTED && stats.compile.input_draws == s.draws);
	assert(stats.compile.instances == s.draws * s.live / s.views);
	assert(stats.compile.dispatches == (s.views > 1 && s.writers == s.views ? s.live : s.writers));
	assert(r->backend.ring.uploads->render_count == s.live);
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	bool native = !strcmp(argv[1], "vulkan");
	assert(native || !strcmp(argv[1], "sdl"));
#ifdef AUDIT
	vrx_compile_mode_t mode = atoi(argv[2]);
	open_device(native, true, mode, points);
	printf("scene,accesses,live_pairs,live,removed,entry_B,records_B,regions,transfer_B,draws,dispatches,t1_B,t2_B,compiler_B,graph_capacity_B,span_capacity_B");
#ifndef CURRENT
	audit_header();
#endif
	puts("");
#else
	open_device(native, false, VRX_COMPILE_OPTIMIZED, points);
	puts("scene,frame,frame_ns,compile_ns,partition_ns,publish_ns,order_ns,draws,dispatches,transfer_B,window_ns,cpu_ns");
#endif
	dispatch    = (vrx_dispatch_t){compute, {6, 1, 1}};
	target_view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	for (unsigned j = 0; j < sizeof(scenes) / sizeof(*scenes); j++) {
		scene_t s = scenes[j];
#ifdef AUDIT
#ifndef CURRENT
		audit_begin();
#endif
		transfers = regions = 0;
		frame(s, 0);
		readback(s);
		verify_output(s, camera(s, 0));
#else
		for (unsigned i = 0; i < 5; i++)
			frame(s, i);
		drain();
		struct {
			vrx_renderer_stats_t stats;
			uint64_t             publication;
		} samples[FRAMES];
		uint64_t cpu = process(), start = SDL_GetTicksNS();
		for (unsigned i = 0; i < FRAMES; i++) {
			publish_ns = 0;
			frame(s, i);
			samples[i].stats       = vrx_renderer_stats(r);
			samples[i].publication = publish_ns;
		}
		drain();
		uint64_t elapsed = SDL_GetTicksNS() - start;
		cpu              = process() - cpu;
		verify_output(s, camera(s, FRAMES - 1));
		for (unsigned i = 0; i < FRAMES; i++) {
			vrx_compile_stats_t a = samples[i].stats.compile;
			printf("%s,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
			s.name, i, samples[i].stats.cpu_frame_ns, a.compile_ns, a.partition_ns, samples[i].publication, a.sort_ns,
			a.emitted_draws, a.dispatches, a.transferred_bytes, elapsed, cpu);
		}
#endif
	}
#ifdef AUDIT
	retire();
#endif
	close_device();
}
