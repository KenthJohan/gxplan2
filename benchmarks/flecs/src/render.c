#include "Vrx.h"
#include "../../support/gpu/vrx_gpu_assets.h"
#include <inttypes.h>
#include <time.h>

static unsigned begin_lane(Frame *f, unsigned lane)
{
	World *w = f->world;
	return w->count * lane / w->config.workers * w->views;
}

static bool pack(void *arg, unsigned lane)
{
	Frame    *f     = arg;
	Config    c     = f->world->config;
	Instance *items = f->instances + begin_lane(f, lane);
	unsigned  n = f->totals[lane], offset = 0;
	for (unsigned i = 0; i < lane; i++)
		offset += f->totals[i];
	f->allocations[lane] = 0;
	for (unsigned j = 0; j < n;) {
		unsigned          end   = n;
		vrx_gring_slice_t slice = f->whole;
		if (c.allocation != WHOLE && !f->reference) {
			if (c.allocation == ENTITY)
				end = j + 1;
			if (c.allocation == BATCH) {
				end = j + 1;
				while (end < n && items[j].table == items[end].table)
					end++;
			}
			if (!vrx_gring_alloc(&f->backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, end - j, {1, 64, 64}}, &slice))
				return false;
			f->allocations[lane]++;
			offset = 0;
		}
		Matrix *models = slice.cpu_ptr;
		for (; j < end; j++, offset++) {
			models[offset] = items[j].model;
			items[j].slice = slice.destination;
			items[j].slice.byte_offset += offset * sizeof(Matrix);
			items[j].slice.byte_size -= offset * sizeof(Matrix);
		}
	}
	return true;
}

static bool compatible(const Instance *a, const Instance *b)
{
	return a->slot + 1 == b->slot && a->phase == b->phase && a->depth == b->depth &&
	       a->binding.mesh == b->binding.mesh && a->binding.material == b->binding.material &&
	       a->slice.byte_size > sizeof(Matrix) && a->slice.byte_offset + sizeof(Matrix) == b->slice.byte_offset;
}

static bool record(void *arg, unsigned lane)
{
	Frame        *f       = arg;
	vrx_encoder_t encoder = vrx_frame_encoder(&f->frame, lane);
	Instance     *items   = f->instances + begin_lane(f, lane);
	for (unsigned j = 0; j < f->totals[lane];) {
		unsigned end = j + 1;
		if (!f->reference && f->world->config.grouped)
			while (end < f->totals[lane] && compatible(items + end - 1, items + end))
				end++;
		Instance          *i    = items + j;
		unsigned           mesh = i->binding.mesh;
		vrx_buffer_slice_t v = f->vertices.destination, k = f->indices.destination;
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v.buffer, v.byte_offset + mesh * 60, 60}, .indices = {k.buffer, k.byte_offset + mesh * 6, 6}, .vertex_stride = sizeof(vertex_t), .index_format = VRX_INDEX_U16, .count = 3},
		.instances      = i->slice,
		.instance_count = end - j,
		.flags          = VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS};
		draw.instances.byte_size = draw.instance_count * sizeof(Matrix);
		vrx_draw_t meta          = {.phase = i->phase, .sequence = i->slot, .material = i->binding.material, .depth = i->depth};
		if (!vrx_encoder_indexed(encoder, meta, &draw))
			return false;
		j = end;
	}
	return true;
}

static void geometry(Frame *f)
{
	Scene    scene = f->world->config.scene;
	unsigned n     = scene == ASTEROIDS ? MESHES : scene == MIXED_WORLD ? 16 :
	                                                                      1;
	REQUIRE(vrx_gring_alloc(&f->backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, n, {0, 60, 4}}, &f->vertices));
	REQUIRE(vrx_gring_alloc(&f->backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, n, {0, 6, 4}}, &f->indices));
	for (unsigned j = 0; j < n; j++) {
		float    c          = shade(j) / 255.f;
		vertex_t triangle[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
		memcpy((vertex_t *)f->vertices.cpu_ptr + 3 * j, triangle, sizeof triangle);
		memcpy((uint16_t *)f->indices.cpu_ptr + 3 * j, (uint16_t[]){0, 1, 2}, 6);
	}
}

void render(Frame *f, Sample *s, bool audit)
{
	World                *w        = f->world;
	Config                c        = w->config;
	const vrx_executor_t *e        = executor(w->pool);
	vrx_phase_desc_t      phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_BACK_TO_FRONT}};
	if (c.scene == UI)
		phases[0].order = VRX_PHASE_STRICT;
	vrx_pass_desc_t pass = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}}, .phases = phases, .phase_count = c.scene == MIXED_WORLD ? 4 : w->views};
	REQUIRE(vrx_backend_begin(&f->backend));
	REQUIRE(vrx_frame_begin(&f->frame, f->backend.resources, &f->backend.ring, &(vrx_frame_desc_t){&pass, 1}));
	project(f, s);
	uint64_t start = SDL_GetTicksNS();
	geometry(f);
	if (c.allocation == WHOLE || f->reference) {
		REQUIRE(vrx_gring_alloc(&f->backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, f->count, {1, 64, 64}}, &f->whole));
		s->allocations++;
	}
	REQUIRE(e->dispatch(e->user, e->workers, pack, f));
	for (unsigned j = 0; j < e->workers; j++)
		s->allocations += f->allocations[j];
	uint64_t packed = SDL_GetTicksNS();
	REQUIRE(e->dispatch(e->user, e->workers, record, f));
	uint64_t recorded = SDL_GetTicksNS();
	if (f->reference) {
		REQUIRE(vrx_frame_compile(&f->frame, &f->list, VRX_COMPILE_REFERENCE));
		REQUIRE(f->list.stats.emitted_draws == f->count);
#ifdef VRX_FLECS_AUDIT
		audit_frame(f);
#endif
	}
	REQUIRE(vrx_frame_compile_parallel(&f->frame, &f->list, VRX_COMPILE_OPTIMIZED, e));
	uint64_t compiled = SDL_GetTicksNS();
	REQUIRE(f->list.stats.instances == f->count && f->list.stats.requested_copies == 2 + s->allocations + f->list.stats.emitted_draws);
#ifdef VRX_FLECS_AUDIT
	if (audit)
		audit_frame(f);
#else
	(void)audit;
#endif
	REQUIRE(vrx_backend_submit(&f->backend, &f->list));
	s->packing   = packed - start;
	s->recording = recorded - packed;
	s->compile   = compiled - recorded;
	s->submit    = SDL_GetTicksNS() - compiled;
}

static uint64_t cpu_time(void)
{
	struct timespec t;
	REQUIRE(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static unsigned frame_number;
static void     report(const Frame *f, const Sample *s, int trial)
{
	const vrx_compile_stats_t *t = &f->list.stats;
	Config                     c = f->world->config;
	printf("frame=%u sample=%d scene=%s layout=%s alloc=%s cull=%s sim=%s workers=%u rate=%u grouped=%d scattered=%d incremental=%d reuse=%d"
	       " entities=%u tables=%u changed=%u migrated=%u replaced=%u ranges=%u longest=%u visible=%u allocations=%u"
	       " packets=%u draws=%u instances=%" PRIu64 " copies=%u requests=%u useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu"
	       " maintain_ns=%" PRIu64 " propagate_ns=%" PRIu64 " query_ns=%" PRIu64 " extract_ns=%" PRIu64 " visibility_ns=%" PRIu64 " pack_ns=%" PRIu64
	       " record_ns=%" PRIu64 " compile_ns=%" PRIu64 " submit_ns=%" PRIu64 " frame_ns=%" PRIu64 " process_ns=%" PRIu64 " busy_ns=%" PRIu64 " tick_ns=%" PRIu64 " tick_interval_ns=%" PRIu64 " latency_ns=%" PRIu64 " step=%u\n",
	++frame_number, trial, ((const char *[]){"forest", "asteroids", "city", "crowd", "particles", "mixed", "ui", "churn"})[c.scene],
	((const char *[]){"handles", "relations", "shared", "external", "hybrid"})[c.layout],
	((const char *[]){"whole", "entity", "batch", "worker"})[c.allocation],
	((const char *[]){"all", "entity", "groups"})[c.visibility], ((const char *[]){"idle", "common", "split"})[c.simulation],
	c.workers, c.rate, c.grouped, c.scattered, c.incremental, c.reuse,
	f->world->count, s->tables, s->changed, s->migrations, s->replacements, s->ranges, s->longest, s->visible, s->allocations,
	t->input_draws, t->emitted_draws, t->instances, t->emitted_copies, t->requested_copies, t->useful_bytes, t->transferred_bytes, t->peak_bytes, t->t1_bytes, f->list.head,
	s->maintenance, s->propagation, s->query, s->extraction, s->visibility, s->packing, s->recording, s->compile, s->submit, s->wall, s->cpu, s->busy, s->tick, s->tick_interval, s->latency, f->world->step);
}

static uint64_t occupied(const World *w)
{
	return pool_busy(w->pool) + (w->simulation != w->pool ? pool_busy(w->simulation) : 0);
}

static SDL_GPUDevice               *device;
static SDL_Window                  *window;
static SDL_GPUTexture              *target;
static SDL_GPUTransferBuffer       *download;
static SDL_GPUGraphicsPipeline     *pipeline;
static SDL_GPUTextureSamplerBinding pairs[MATERIALS];
static vrx_sdlgpu_material_t        materials[MATERIALS];

void graphics_init(void)
{
	REQUIRE(SDL_Init(SDL_INIT_VIDEO));
	window = SDL_CreateWindow("Flecs VRX", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	REQUIRE(window && device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
	REQUIRE(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
	target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){.type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1});
	download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = PIXELS * 4});
	REQUIRE(target && download);
	static const uint32_t shader[] =
#include "scaling_spv.h"
	;
	pipeline = grid_pipeline(device, window, shader, sizeof shader, 1);
	create_materials(device, pairs, materials);
}

void graphics_fini(void)
{
	SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
	for (unsigned j = 0; j < MATERIALS; j++)
		SDL_ReleaseGPUTexture(device, pairs[j].texture);
	SDL_ReleaseGPUSampler(device, pairs[0].sampler);
	SDL_ReleaseGPUTransferBuffer(device, download);
	SDL_ReleaseGPUTexture(device, target);
	SDL_ReleaseWindowFromGPUDevice(device, window);
	SDL_DestroyGPUDevice(device);
	SDL_DestroyWindow(window);
	SDL_Quit();
}

/* Check after changes, including deletion with prior submissions outstanding.
 * Read back before reusing the offscreen target for the direct control. */
static void compare(Frame *f)
{
	static uint32_t pixels[PIXELS];
	check_world(f->world);
	memcpy(pixels, read_pixels(device, target, download), sizeof pixels);
	SDL_UnmapGPUTransferBuffer(device, download);
	bool painted = false;
	for (unsigned j = 0; j < PIXELS; j++)
		painted |= pixels[j] != 0xff000000u;
	REQUIRE(painted);
	printf("verified=%u crc=%08x\n", frame_number, SDL_crc32(0, pixels, sizeof pixels));
	f->reference = true;
	render(f, &(Sample){0}, true);
	frame_number++;
	REQUIRE(!memcmp(pixels, read_pixels(device, target, download), sizeof pixels));
	SDL_UnmapGPUTransferBuffer(device, download);
	f->reference = false;
}

void run_case(Config c, int samples)
{
	World w;
	world_init(&w, c);
	unsigned n          = w.count * w.views;
	unsigned per_worker = (n + c.workers - 1) / c.workers;
	Frame    f          = {.world = &w, .instances = calloc(n, sizeof(Instance))};
	REQUIRE(f.instances);
	REQUIRE(vrx_frame_init(&f.frame, &(vrx_encoder_desc_t){c.workers, per_worker, per_worker * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_init(&f.list);
	uint32_t           storage = (80 * n + 255) & ~255u;
	vrx_frame_limits_t limits  = {storage + 73728, 65536, 8192, storage, n * 2 + 2};
	REQUIRE(vrx_sdlgpu_init(&f.backend, device, window, &limits));
	*vrx_sdlgpu_views(&f.backend)    = (vrx_sdlgpu_views_t){&(vrx_sdlgpu_pipeline_t){pipeline, {1, 64, 64}}, 1, materials, TEXTURES, target};
	f.backend.max_instances_per_draw = 16384;
	uint64_t last_tick               = 0;
	int      end                     = samples == 1 ? samples : samples + 11;
	for (int trial = -4; trial < end; trial++) {
		Sample   s    = {0};
		uint64_t busy = occupied(&w), cpu = cpu_time(), start = SDL_GetTicksNS();
		update(&w, &s);
		Batch *batch = w.motion ? begin_tick(&w, &s) : NULL;
		render(&f, &s, trial == -4);
		if (batch) {
			finish_tick(&w, &s, batch);
			s.tick_interval = s.tick_end - last_tick;
			last_tick       = s.tick_end;
		}
		s.wall = SDL_GetTicksNS() - start;
		s.cpu  = cpu_time() - cpu;
		s.busy = occupied(&w) - busy;
		if (trial >= samples) {
			REQUIRE(SDL_WaitForGPUIdle(device));
			s.latency = SDL_GetTicksNS() - start;
		}
		if (trial >= 0)
			report(&f, &s, trial);
		else
			frame_number++;
		if (trial == -4 || trial == samples - 1 || trial == end - 1)
			compare(&f);
	}
	REQUIRE(vrx_backend_fini(&f.backend));
	vrx_t2cmd_list_free(&f.list);
	vrx_frame_fini(&f.frame);
	free(f.instances);
	world_fini(&w);
}
