#pragma once
#include "../../../vendor/vrx/src/compiler/plan.h"

typedef enum { UNIQUE_GRID,
	SHARED,
	SAME,
	CUT,
	SEPARATE,
	WORLD } workload_t;
typedef struct {
	const char *name;
	workload_t  work;
	unsigned    changes;
} scene_case_t;

typedef struct {
	vrx_draw_t meta;
	unsigned   mesh, cell, interval;
} object_t;

static bool blend, full_comparisons;
bool        vrx_bench_frame_only;

extern __typeof__(SDL_CreateGPUGraphicsPipeline) __real_SDL_CreateGPUGraphicsPipeline;
SDL_GPUGraphicsPipeline                         *__wrap_SDL_CreateGPUGraphicsPipeline(SDL_GPUDevice *device, const SDL_GPUGraphicsPipelineCreateInfo *src)
{
	SDL_GPUGraphicsPipelineCreateInfo info  = *src;
	SDL_GPUColorTargetDescription     color = *src->target_info.color_target_descriptions;
	if (blend) {
		color.blend_state = (SDL_GPUColorTargetBlendState){
		.enable_blend = true, .src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA, .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, .color_blend_op = SDL_GPU_BLENDOP_ADD, .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, .alpha_blend_op = SDL_GPU_BLENDOP_ADD};
		info.target_info.color_target_descriptions = &color;
	}
	return __real_SDL_CreateGPUGraphicsPipeline(device, &info);
}

static SDL_GPUGraphicsPipeline *alpha_pipeline(SDL_GPUDevice *device, SDL_Window *window)
{
	static const uint32_t shader[] =
#include "alpha_spv.h"
	;
	blend                           = true;
	SDL_GPUGraphicsPipeline *result = grid_pipeline(device, window, shader, sizeof(shader), 1);
	blend                           = false;
	return result;
}

/* Disable only consumption of the proof, leaving all ordering and
 * classification costs in both trials. The batch timer starts afterwards. */
extern __typeof__(vrx_order_phase) __real_vrx_order_phase;
bool                               __wrap_vrx_order_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	if (!__real_vrx_order_phase(phase, inputs))
		return false;
	if (full_comparisons)
		for (unsigned j = 0; j < phase->count; j = phase->scratch[j].interval.end)
			phase->scratch[j].interval.state_batches = false;
	return true;
}

static object_t               objects[MAX_INPUT], ordered[MAX_INPUT];
static const vrx_phase_desc_t world[] = {
{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE},
{VRX_PHASE_BACK_TO_FRONT}, {VRX_PHASE_STRICT}, {VRX_PHASE_STRICT}};

static object_t object(scene_case_t scene, unsigned j)
{
	object_t o = {.meta = {.sequence = j, .material = material_id(MATERIAL, j)}, .cell = j};
	if (scene.work != WORLD) {
		o.meta.phase = j / 25000;
		unsigned cut = 25000 - scene.changes;
		if (j >= cut && j < 25000) {
			o.mesh = 1;
			if (scene.work == CUT) {
				o.interval   = 1;
				o.meta.flags = j == cut ? VRX_BOUNDARY_BEFORE : 0;
			}
		}
		if (scene.work == SEPARATE && j >= cut)
			o.meta.phase++;
	} else if (j < 90000) {
		o.meta.phase = j / 30000;
	} else if (j < 94000) {
		o.meta.phase = 3;
		o.meta.depth = j * 7919 % 1024;
		o.mesh       = 1 + j % 16;
	} else if (j < 98000) {
		/* Overlap each pair. Alpha records near before far. UI paints
		 * high material first, so state sorting would reverse the result. */
		bool alpha      = j < 96000;
		o.cell          = j & ~1u;
		o.meta.phase    = alpha ? 4 : 5;
		o.meta.pipeline = alpha;
		o.meta.depth    = alpha ? 1 + j % 2 : 0;
		o.meta.material = (j % 2 == 0) == alpha ? 32 : 224;
		o.mesh          = 127;
	} else {
		o.meta.phase    = 6;
		o.meta.material = 255;
		o.mesh          = 32 + j % 2;
	}
	return o;
}

/* Independent lexicographic oracle. Phase four is also the last opaque
 * phase of SEPARATE, so use the actual declaration to select its order. */
static const vrx_phase_desc_t *orders;

static int compare_objects(const void *left, const void *right)
{
	const object_t  *a = left, *b = right;
	const vrx_draw_t x = a->meta, y = b->meta;
	if (x.phase != y.phase)
		return (int)x.phase - (int)y.phase;
	if (a->interval != b->interval)
		return (int)a->interval - (int)b->interval;
	if (orders[x.phase].order == VRX_PHASE_OPAQUE) {
		if (x.material != y.material)
			return (int)x.material - (int)y.material;
		if (x.depth != y.depth)
			return (int)x.depth - (int)y.depth;
	}
	if (orders[x.phase].order == VRX_PHASE_BACK_TO_FRONT && x.depth != y.depth)
		return (int)y.depth - (int)x.depth;
	return (int)x.sequence - (int)y.sequence;
}

static unsigned state_packets(const vrx_workspace_t *w)
{
	unsigned fast = 0;
	for (unsigned p = 0; p < w->schedule.phase_count; p++) {
		const vrx_phase_plan_t *phase = &w->phases[p];
		for (unsigned i = 0; i < phase->count;) {
			vrx_interval_t interval = phase->scratch[i].interval;
			CHECK(i < interval.end && interval.end <= phase->count);
			if (interval.state_batches)
				fast += interval.end - i;
			i = interval.end;
		}
	}
	return fast;
}

static void check_plan(const vrx_t2cmd_list_t *list, unsigned base, bool reference)
{
	unsigned               rank = 0;
	const vrx_workspace_t *w    = list->workspace;
	for (unsigned p = 0; p < w->schedule.phase_count; p++) {
		const vrx_phase_plan_t *phase = &w->phases[p];
		for (size_t j = 0; j < phase->used; j++) {
			const vrx_batch_t           *batch = &phase->batches[j];
			const vrx_upload_request_t  *table = list->ring->uploads->requests + batch->request;
			const vrx_instance_record_t *rows  = (const void *)(list->ring->mapped_base + table->source_offset);
			const object_t              *first = ordered + rank;
			for (unsigned k = 0; k < batch->instances; k++) {
				CHECK(rank < MAX_INPUT);
				const object_t *o = ordered + rank++;
				CHECK(o->meta.phase == p && first->interval == o->interval && first->mesh == o->mesh && first->meta.material == o->meta.material);
				CHECK(rows[k].index == base + o->meta.sequence);
			}
			CHECK(!reference || batch->instances == 1);
		}
	}
	CHECK(rank == MAX_INPUT);
}

static void check_scene(SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
grid_t grid, bool reference, bool mixed)
{
	static uint32_t expected[PIXELS];
	const uint32_t *pixels = read_pixels(device, target, download);
	for (unsigned j = 0; j < MAX_INPUT; ++j) {
		const object_t *o = objects + j;
		unsigned        x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
		uint32_t        pixel = pixels[y * WIDTH + x];
		if (j != o->cell)
			CHECK(pixel == 0xff000000u);
		else if (mixed && o->meta.phase == 4) {
			/* 50% near green 32 over 50% far green 224 on black. */
			CHECK(abs((int)((pixel >> 8) & 255) - 72) <= 1);
		} else {
			unsigned green = mixed && o->meta.phase == 5 ? 32 : o->meta.material;
			CHECK(pixel == (0xff000000u | (green << 8) | shade(o->mesh) * 0x10001u));
		}
	}
	if (reference)
		memcpy(expected, pixels, sizeof(expected));
	else
		CHECK(!memcmp(expected, pixels, sizeof(expected)));
	SDL_UnmapGPUTransferBuffer(device, download);
}

typedef struct {
	vrx_compile_stats_t stats;
	upload_times_t      backend;
	size_t              bytes;
	unsigned            fast;
	uint64_t            prepare, record, compile, cpu;
} frame_sample_t;

static void measure_policy(SDL_GPUDevice *device, vrx_backend_t *b, SDL_GPUTransferBuffer *download,
vrx_frame_t *frame, vrx_t2cmd_list_t *list, unsigned *number, scene_case_t scene, grid_t grid, const char *policy, bool first)
{
	static const vrx_phase_desc_t opaque[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}};
	static const vrx_phase_desc_t strict[] = {{VRX_PHASE_STRICT}};
	unsigned                      n        = grid.cols * grid.rows;
	sweep                                  = scene.work == UNIQUE_GRID;
	orders                                 = sweep ? strict : scene.work == WORLD ? world :
	                                                                                opaque;
	const vrx_pass_desc_t pass             = {
	            .color       = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}},
	            .phases      = orders,
	            .phase_count = sweep ? 1 : scene.work == WORLD ? SDL_arraysize(world) :
	                                                             4 + (scene.work == SEPARATE)};
	if (!sweep) {
		CHECK(n == MAX_INPUT);
		for (unsigned j = 0; j < n; j++)
			ordered[j] = objects[j] = object(scene, j);
		qsort(ordered, n, sizeof(*ordered), compare_objects);
	}
	frame_sample_t results[CHECKS + WARMUP + SAMPLES] = {0};
	for (unsigned k = 0; k < SDL_arraysize(results); k++) {
		bool            reference = k == 0, checked = k < CHECKS || k == SDL_arraysize(results) - 1;
		frame_sample_t *r = results + k;
		direct_sdl        = sweep && !reference;
		upload_times      = (upload_times_t){0};
		CHECK(vrx_backend_begin(b));
		CHECK(vrx_frame_begin(frame, b->resources, &b->transforms, &(vrx_frame_desc_t){&pass, 1}));
		vrx_gring_slice_t v, i, m;
		uint64_t          start = SDL_GetTicksNS();
		prepare(b, grid, &v, &i, &m);
		if (scene.work == WORLD) {
			for (unsigned j = 90000; j < 98000; j++)
				grid_matrix((float *)m.cpu_ptr + 16 * j, grid, objects[j].cell, objects[j].meta.depth / 1024.f);
		}
		uint64_t      ready = SDL_GetTicksNS();
		vrx_encoder_t e     = vrx_frame_encoder(frame, 0);
		if (sweep)
			record(e, UNIQUE, n, v.destination, i.destination, m.destination);
		else
			for (unsigned j = 0; j < n; j++) {
				vrx_gcmd_indexed_t draw = grid_draw(j, objects[j].mesh, v.destination, i.destination, m.destination);
				CHECK(vrx_encoder_indexed(e, objects[j].meta, &draw));
			}
		uint64_t recorded = SDL_GetTicksNS();
		CHECK(vrx_frame_compile(frame, list, reference ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
		uint64_t compiled = SDL_GetTicksNS();
		if (k < CHECKS && !sweep)
			check_plan(list, m.destination.byte_offset / 64, reference);
		CHECK(vrx_backend_submit(b, list));
		r->backend = upload_times;
		r->prepare = ready - start;
		r->record  = recorded - ready;
		r->compile = compiled - recorded;
		r->cpu     = b->cpu_frame_ns;
		r->stats   = list->stats;
		r->bytes   = list->head;
		r->fast    = state_packets(list->workspace);
		if (checked) {
			if (sweep)
				verify(device, vrx_sdlgpu_views(b)->offscreen_target, download, UNIQUE, grid, first && reference);
			else
				check_scene(device, vrx_sdlgpu_views(b)->offscreen_target, download, grid, first && reference, scene.work == WORLD);
		}
	}
	for (unsigned k = 0; k < SDL_arraysize(results); k++) {
		const frame_sample_t      *r = results + k;
		const vrx_compile_stats_t *t = &r->stats;
		printf("frame=%u scene=%s policy=%s sample=%d input=%u draws=%u instances=%" PRIu64 " fast=%u buffers=%" PRIu64 " materials=%u"
		       " requests=%u copies=%u useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu"
		       " prepare_ns=%" PRIu64 " record_ns=%" PRIu64 " compile_ns=%" PRIu64 " cpu_ns=%" PRIu64
		       " validate_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64 " wait_ns=%" PRIu64 " validation_ns=%" PRIu64 " replay_ns=%" PRIu64 " submit_ns=%" PRIu64 "\n",
		++*number, scene.name, policy, (int)k - CHECKS - WARMUP, t->input_draws, t->emitted_draws, t->instances, r->fast, t->buffer_changes, t->material_changes,
		t->requested_copies, t->emitted_copies, t->useful_bytes, t->transferred_bytes, t->peak_bytes, t->t1_bytes, r->bytes,
		r->prepare, r->record, r->compile, r->cpu, t->validate_ns, t->sort_ns, t->batch_ns, r->backend.wait, r->backend.validate, r->backend.replay, r->backend.submit);
	}
}

static void policies(SDL_GPUDevice *device, vrx_backend_t *b, SDL_GPUTransferBuffer *download,
vrx_frame_t *frame, vrx_t2cmd_list_t *list, unsigned *number)
{
	CHECK(getenv("ROTATION"));
	unsigned rotation = (unsigned)atoi(getenv("ROTATION"));
	CHECK(rotation < 4);
	bool                 reverse    = getenv("REVERSE") != NULL;
	const grid_t         sizes[]    = {{100, 10}, {400, 250}};
	const replay_state_t bindings[] = {GEOMETRY_STATE, VERTEX_ONLY, INDEX_ONLY, NEITHER};
	const char          *labels[]   = {"both", "vertex", "index", "neither"};
	for (unsigned g = 0; g < 2; g++)
		for (unsigned k = 0; k < 4; k++) {
			unsigned j   = (rotation + k) % 4;
			replay_state = bindings[j];
			measure_policy(device, b, download, frame, list, number, (scene_case_t){"unique", UNIQUE_GRID, 0}, sizes[g ^ reverse], labels[j], k == 0);
		}
#ifndef VRX_BENCH_AUDIT
	if (rotation)
		return;
	const char        *checks[] = {"local", "full", "frame"};
	const scene_case_t scenes[] = {
	{"shared", SHARED, 0}, {"same1", SAME, 1}, {"cut1", CUT, 1}, {"phase1", SEPARATE, 1},
	{"same8", SAME, 8}, {"cut8", CUT, 8}, {"phase8", SEPARATE, 8}, {"world", WORLD, 0}};
	for (unsigned i = 0; i < SDL_arraysize(scenes); i++)
		for (unsigned k = 0; k < 3; k++) {
			unsigned j           = reverse ? 2 - k : k;
			full_comparisons     = j == 1;
			vrx_bench_frame_only = j == 2;
			measure_policy(device, b, download, frame, list, number, scenes[reverse ? SDL_arraysize(scenes) - 1 - i : i], sizes[1], checks[j], k == 0);
		}
#endif
}
