/* Offscreen draw scaling. The backend retains ownership of every fence. */
#include "vrx_gpu_grid.h"

upload_times_t upload_times;
static void    prepare(vrx_backend_t *b, grid_t grid, vrx_gring_slice_t *v, vrx_gring_slice_t *i, vrx_gring_slice_t *m)
{
	unsigned n = grid.cols * grid.rows;
	CHECK(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, n * 3, {0, sizeof(vertex_t), 4}}, v));
	CHECK(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, n, {0, 6, 4}}, i));
	CHECK(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, n, {1, 64, 64}}, m));
	fill_grid(grid, v, i, m);
}

#ifdef VRX_BENCH_POLICIES
#include "vrx_gpu_policies.h"
#else
#ifdef VRX_BENCH_SCHEDULING
#include "pool.h"
#include "../../../vendor/vrx/src/compiler/plan.h"

static test_pool_t pool;
static const char *strategies[] = {"serial", "front", "auto", "restricted"};
static unsigned    strategy;
static bool        integrated;

static uint64_t monotonic_ns(void)
{
	struct timespec t;
	CHECK(!clock_gettime(CLOCK_MONOTONIC, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static bool compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, bool reference)
{
	if (reference || !strategy)
		return vrx_frame_compile(frame, list, reference ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED);
	if (!integrated && strategy == 1) {
		vrx_thresholds_t thresholds = vrx_parallel_thresholds;
		thresholds.emit_workers     = UINT32_MAX;
		return vrx_compile(frame, list, VRX_COMPILE_OPTIMIZED, &pool.executor, thresholds);
	}
	return vrx_frame_compile_parallel(frame, list, VRX_COMPILE_OPTIMIZED, &pool.executor);
}
#else
static const grid_t grids[] = {{40, 25}, {125, 80}, {250, 200}, {400, 250}};
#endif

typedef struct {
	vrx_compile_stats_t stats;
	size_t              t2;
#ifdef VRX_BENCH_SCHEDULING
	uint64_t submitted_ns;
#endif
	upload_times_t backend;
	uint64_t       prepare, record, compile, cpu, completion_wait, latency, interval;
} sample_t;

static void report(const sample_t *s, unsigned frame, scene_t scene, int n, bool latency)
{
	const vrx_compile_stats_t *t = &s->stats;
	printf("frame=%u scene=%s mode=%s sample=%d input=%u draws=%u instances=%" PRIu64 " materials=%u samplers=%" PRIu64
	       " requests=%u copies=%u useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu"
	       " prepare_ns=%" PRIu64 " record_ns=%" PRIu64 " compile_ns=%" PRIu64 " cpu_ns=%" PRIu64
	       " wait_ns=%" PRIu64 " validation_ns=%" PRIu64 " replay_ns=%" PRIu64 " submit_ns=%" PRIu64
	       " completion_wait_ns=%" PRIu64 " latency_ns=%" PRIu64 " interval_ns=%" PRIu64
#ifdef VRX_BENCH_SCHEDULING
	       " strategy=%s submitted_ns=%" PRIu64
#endif
	       "\n",
	frame, names[scene], latency ? "latency" : "throughput", n, t->input_draws, t->emitted_draws, t->instances,
	t->material_changes, t->sampler_changes, t->requested_copies, t->emitted_copies, t->useful_bytes, t->transferred_bytes,
	t->peak_bytes, t->t1_bytes, s->t2, s->prepare, s->record, s->compile, s->cpu,
	s->backend.wait, s->backend.validate, s->backend.replay, s->backend.submit, s->completion_wait, s->latency, s->interval
#ifdef VRX_BENCH_SCHEDULING
	,
	strategies[strategy], s->submitted_ns
#endif
	);
}

static void measure(SDL_GPUDevice *device, vrx_backend_t *b, SDL_GPUTransferBuffer *download, vrx_frame_t *frame,
vrx_t2cmd_list_t *list, scene_t scene, grid_t grid, bool latency, unsigned *number)
{
	const vrx_phase_desc_t phases[]                           = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}};
	const vrx_pass_desc_t  pass                               = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}},
	                               .phases                              = phases,
	                               .phase_count                         = scene == PHASES ? 4 : 1};
	const vrx_frame_desc_t desc                               = {&pass, 1};
	unsigned               inputs                             = grid.cols * grid.rows;
	sample_t               results[CHECKS + WARMUP + SAMPLES] = {0};
	uint64_t               previous                           = 0;
	for (unsigned k = 0; k < SDL_arraysize(results); k++) {
		sample_t *s    = results + k;
		upload_times   = (upload_times_t){0};
		uint64_t start = SDL_GetTicksNS();
		CHECK(vrx_backend_begin(b));
		CHECK(vrx_frame_begin(frame, b->resources, &b->ring, &desc));
		vrx_gring_slice_t v, i, m;
		uint64_t          begin = SDL_GetTicksNS();
		prepare(b, grid, &v, &i, &m);
		uint64_t ready = SDL_GetTicksNS();
		record(vrx_frame_encoder(frame, 0), scene, inputs, v.destination, i.destination, m.destination);
		uint64_t recorded = SDL_GetTicksNS();
#ifdef VRX_BENCH_SCHEDULING
		CHECK(compile(frame, list, k == 0));
#else
		CHECK(vrx_frame_compile(frame, list, k == 0 ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
#endif
		uint64_t compiled = SDL_GetTicksNS();
		CHECK(vrx_backend_submit(b, list));
		uint64_t submitted = SDL_GetTicksNS();
#ifdef VRX_BENCH_SCHEDULING
		s->submitted_ns = monotonic_ns();
#endif
		s->backend = upload_times;
		if (latency) {
			CHECK(SDL_WaitForGPUFences(device, true, &((vrx_sdlgpu_state_t *)b->state)->fences[b->ring.frame_index], 1));
			uint64_t done      = SDL_GetTicksNS();
			s->latency         = done - start;
			s->completion_wait = upload_times.wait;
		} else if (k >= CHECKS + WARMUP) {
			s->interval = submitted - previous;
		}
		previous   = submitted;
		s->prepare = ready - begin;
		s->record  = recorded - ready;
		s->compile = compiled - recorded;
		s->cpu     = b->cpu_frame_ns;
		s->stats   = list->stats;
		s->t2      = list->head;
		CHECK(s->stats.input_draws == inputs && s->stats.instances == inputs);
		CHECK(s->stats.useful_bytes == 146 * inputs && s->stats.transferred_bytes == 146 * inputs);
		CHECK(s->stats.requested_copies == s->stats.emitted_draws + 3);
		CHECK(s->stats.emitted_copies == (k ? 3 : inputs + 3));
		if (k < CHECKS || k == SDL_arraysize(results) - 1)
			verify(device, vrx_sdlgpu_views(b)->offscreen_target, download, scene, grid, k == 0);
	}
	for (int n = -CHECKS - WARMUP; n < SAMPLES; n++)
		report(results + (n + CHECKS + WARMUP), ++*number, scene, n, latency);
}

#endif

int main(int argc, char **argv)
{
	CHECK(argc == 2 && (!strcmp(argv[1], "latency") || !strcmp(argv[1], "throughput")));
	bool latency = !strcmp(argv[1], "latency");
	CHECK(SDL_Init(SDL_INIT_VIDEO));
	SDL_Window    *window = SDL_CreateWindow("VRX GPU scaling", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	CHECK(window && device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
	CHECK(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
	SDL_GPUTexture        *target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
	                                                               .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1});
	SDL_GPUTransferBuffer *download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){
	                                                                      .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = PIXELS * 4});
	CHECK(target && download);
	vrx_sdlgpu_pipeline_t        pipelines[2] = {{pipeline(device, window), {1, 64, 64}}};
	SDL_GPUTextureSamplerBinding pairs[MATERIALS];
	vrx_sdlgpu_material_t        materials[MATERIALS];
	create_materials(device, pairs, materials);
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, MAX_INPUT, MAX_INPUT * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_backend_t b;
	enum { MIB = 1024 * 1024 };
	const vrx_frame_limits_t limits = {15 * MIB, 6 * MIB, MIB, 8 * MIB, MAX_INPUT + 3};
	CHECK(vrx_sdlgpu_init(&b, device, window, &limits));
	*vrx_sdlgpu_views(&b) = (vrx_sdlgpu_views_t){pipelines, 1, materials, MATERIALS, target};
	unsigned number       = 0;
#ifdef VRX_BENCH_POLICIES
	CHECK(!latency);
	pipelines[1]                         = (vrx_sdlgpu_pipeline_t){alpha_pipeline(device, window), {1, 64, 64}};
	vrx_sdlgpu_views(&b)->pipeline_count = 2;
	policies(device, &b, download, &frame, &list, &number);
#elif defined(VRX_BENCH_SCHEDULING)
	integrated = getenv("VRX_INTEGRATED") != NULL;
	if (integrated) {
		strategies[1] = "two";
		strategies[2] = "four";
		strategies[3] = "eight";
	}
	const scene_t scenes[] = {PHASES, MIXED, UNIQUE};
	for (unsigned i = 0; i < SDL_arraysize(strategies); i++) {
		strategy = getenv("REVERSE") ? SDL_arraysize(strategies) - i - 1 : i;
		pool     = (test_pool_t){0};
		if (strategy)
			pool_init(&pool, integrated ? 1u << strategy : (strategy == 3 ? 2 : 8));
		for (unsigned j = 0; j < SDL_arraysize(scenes); j++)
			measure(device, &b, download, &frame, &list, scenes[j], (grid_t){400, 250}, latency, &number);
		if (strategy)
			pool_fini(&pool);
	}
#else
	for (unsigned g = 0; g < SDL_arraysize(grids); g++)
		for (unsigned j = 0; j < SDL_arraysize(names); j++)
			measure(device, &b, download, &frame, &list, j, grids[g], latency, &number);
#endif
	size_t pipeline_count = vrx_sdlgpu_views(&b)->pipeline_count;
	CHECK(vrx_backend_fini(&b));
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	for (unsigned i = 0; i < pipeline_count; ++i)
		SDL_ReleaseGPUGraphicsPipeline(device, pipelines[i].pipeline);
	for (unsigned j = 0; j < MATERIALS; j++)
		SDL_ReleaseGPUTexture(device, pairs[j].texture);
	SDL_ReleaseGPUSampler(device, pairs[0].sampler);
	SDL_ReleaseGPUTransferBuffer(device, download);
	SDL_ReleaseGPUTexture(device, target);
	SDL_ReleaseWindowFromGPUDevice(device, window);
	SDL_DestroyGPUDevice(device);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}
