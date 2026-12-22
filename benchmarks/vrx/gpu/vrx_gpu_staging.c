/* Offscreen upload experiments. Keep all readbacks outside sampled series. */
#include "vrx_gpu_staging.h"
enum { WRITES = 8192,
	MIB       = 1024 * 1024,
	CHUNKS    = 64 };
#include "vrx_gpu_placement.h"

upload_times_t                upload_times;
static SDL_GPUDevice         *device;
static SDL_Window            *window;
static SDL_GPUTexture        *target;
static SDL_GPUTransferBuffer *download;
static vrx_sdlgpu_pipeline_t  graphics[2];
#ifdef VRX_BENCH_REPLAY
#ifdef VRX_BENCH_MEMORY
#include <dlfcn.h>
#include "../../support/gpu/vrx_gpu_rss.h"
static void (*sample_memory)(unsigned, unsigned, size_t, int);
#endif
static bool   reverse_order;
static bool   sdl_pair;
static grid_t sweep_grid;
#ifdef VRX_BENCH_VALIDATION
vrx_validation_cost_t vrx_validation_cost;
#endif
#endif
static vrx_sdlgpu_material_t       materials[MATERIALS];
static vrx_frame_t                 frame;
static vrx_t2cmd_list_t            list;
static unsigned                    number;
static bool                        latency;
static const char                 *policies[] = {"full", "static", "direct", "bulk", "shared", "conditional", "pack", "fixed", "adaptive"};
static const vrx_allocation_kind_t kinds[]    = {VRX_ALLOC_VERTEX, VRX_ALLOC_INDEX, VRX_ALLOC_STORAGE};
static const vrx_buffer_usage_t    usages[]   = {VRX_BUFFER_VERTEX, VRX_BUFFER_INDEX, VRX_BUFFER_STORAGE};
static const grid_t                large = {400, 250}, small = {64, 64};
static SDL_GPUBuffer              *native[2];
static vrx_buffer_slice_t          meshes[2];

static grid_t dimensions(const series_t *s)
{
#ifdef VRX_BENCH_REPLAY
	if (sweep)
		return sweep_grid;
#endif
	return s->work == GRID ? small : large;
}
static void triangle(void *vertices, void *indices, unsigned j)
{
	float    c   = shade(j) / 255.f;
	vertex_t v[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
	memcpy(vertices, v, sizeof(v));
	memcpy(indices, (uint16_t[]){0, 1, 2}, 6);
}

static inline void matrix(void *out, grid_t grid, unsigned j)
{
	unsigned x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
	float    m[16] = {[0] = 1.f / grid.cols, [5] = 1.f / grid.rows, [10] = 1, [15] = 1, [12] = (2.f * x + 1) / WIDTH - 1, [13] = 1 - (2.f * y + 1) / HEIGHT};
	memcpy(out, m, sizeof(m));
}

static void prefill(vrx_backend_t *b)
{
	uint64_t               start = SDL_GetTicksNS();
	SDL_GPUTransferBuffer *src   = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 66 * MAX_INPUT});
	CHECK(src);
	uint8_t *base = SDL_MapGPUTransferBuffer(device, src, false);
	CHECK(base);
	for (unsigned a = 0; a < 2; a++) {
		unsigned size = (a ? 6 : 60) * MAX_INPUT;
		native[a]     = SDL_CreateGPUBuffer(device, &(SDL_GPUBufferCreateInfo){.size = size, .usage = a ? SDL_GPU_BUFFERUSAGE_INDEX : SDL_GPU_BUFFERUSAGE_VERTEX});
		CHECK(native[a]);
		CHECK(vrx_sdlgpu_backend_import_buffer(b, native[a], &(vrx_buffer_desc_t){size, usages[a], VRX_MEMORY_GPU, NULL}, &meshes[a].buffer));
		meshes[a].byte_size = size;
	}
	uint64_t allocated = SDL_GetTicksNS();
	for (unsigned j = 0; j < MAX_INPUT; j++)
		triangle(base + 60 * j, base + 60 * MAX_INPUT + 6 * j, j);
	uint64_t filled = SDL_GetTicksNS();
	SDL_UnmapGPUTransferBuffer(device, src);
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	for (unsigned a = 0; a < 2; a++)
		SDL_UploadToGPUBuffer(pass, &(SDL_GPUTransferBufferLocation){src, a * 60 * MAX_INPUT}, &(SDL_GPUBufferRegion){native[a], 0, meshes[a].byte_size}, false);
	SDL_EndGPUCopyPass(pass);
	SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	CHECK(fence && SDL_WaitForGPUFences(device, true, &fence, 1));
	SDL_ReleaseGPUFence(device, fence);
	SDL_ReleaseGPUTransferBuffer(device, src);
	printf("setup_ns=%" PRIu64 " allocate_ns=%" PRIu64 " fill_ns=%" PRIu64 " submit_ns=%" PRIu64 " wait_ns=%" PRIu64 "\n", SDL_GetTicksNS() - start, allocated - start, filled - allocated, upload_times.submit, upload_times.wait);
}

/* Reserve all groups before filling. The draw loop addresses the same
 * contiguous destination slices independent of source placement. */
static void draw(const series_t *s, vrx_backend_t *b, observation_t *r)
{
	grid_t            grid = dimensions(s);
	unsigned          n = grid.cols * grid.rows, group = n / s->groups;
	bool              persistent = s->policy == STATIC_MESH;
	vrx_gring_slice_t v[1024], i[1024], m[1024];
	uint64_t          start = SDL_GetTicksNS();
	if (s->policy == BULK) {
		vrx_gring_block_t vertices, indices;
		CHECK(vrx_gring_alloc_block(&b->ring, s->groups, &(vrx_allocation_t){VRX_ALLOC_VERTEX, group, {0, 60, 4}}, &vertices));
		CHECK(vrx_gring_alloc_block(&b->ring, s->groups, &(vrx_allocation_t){VRX_ALLOC_INDEX, group, {0, 6, 4}}, &indices));
		v[0] = vertices.first;
		i[0] = indices.first;
		for (unsigned g = 1; g < s->groups; g++) {
			v[g].cpu_ptr = (uint8_t *)vertices.first.cpu_ptr + g * vertices.stride;
			i[g].cpu_ptr = (uint8_t *)indices.first.cpu_ptr + g * indices.stride;
		}
	}
	for (unsigned g = 0; g < s->groups; g++) {
		if (!persistent && s->policy != BULK) {
			CHECK(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, group, {0, 60, 4}}, &v[g]));
			CHECK(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, group, {0, 6, 4}}, &i[g]));
		}
		CHECK(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, group, {1, 64, 64}}, &m[g]));
	}
	uint64_t allocated = SDL_GetTicksNS();
	if (persistent) {
		for (unsigned j = 0; j < n; j++)
			matrix((uint8_t *)m[0].cpu_ptr + 64 * j, grid, j);
	} else if (s->work == GEOMETRY) {
		fill_grid(grid, v, i, m);
	} else {
		for (unsigned g = 0; g < s->groups; g++)
			for (unsigned j = 0; j < group; j++) {
				unsigned id = g * group + j;
				triangle((uint8_t *)v[g].cpu_ptr + 60 * j, (uint8_t *)i[g].cpu_ptr + 6 * j, id);
				matrix((uint8_t *)m[g].cpu_ptr + 64 * j, grid, id);
			}
	}
	uint64_t filled = SDL_GetTicksNS();
	record(vrx_frame_encoder(&frame, 0), s->scene, n, persistent ? meshes[0] : v[0].destination, persistent ? meshes[1] : i[0].destination, m[0].destination);
	r->record  = SDL_GetTicksNS() - filled;
	r->reserve = allocated - start;
	r->fill    = filled - allocated;
}

/* Source quotas only. A complete manifest gives an exact, aligned bound
 * before publication. Reject the entire fixed plan on overflow and time
 * the ordinary shared-cursor retry, with no change to GPU slot strides. */
static void budgets(vrx_upload_plan_t *plan, observation_t *r, policy_t policy, unsigned phase, unsigned bytes[3])
{
	unsigned total = 0;
	for (unsigned a = 0; a < 3; a++) {
		bytes[a]             = phase == 0 ? MIB : phase == a + 1 ? 2 * MIB :
		                                                           MIB / 4;
		r->budget[a]         = policy == FIXED ? MIB : bytes[a];
		plan->source_base[a] = total;
		total += r->budget[a];
		if (bytes[a] > r->budget[a])
			r->failures++;
	}
	CHECK(total <= plan->limits.staging_bytes && !plan->used.count);
	plan->partitioned = !r->failures;
}

static void produce(const series_t *s, vrx_backend_t *b, observation_t *r, unsigned seed, unsigned phase)
{
	vrx_gring_allocator_t *ring = &b->ring;
	vrx_gring_slice_t      slices[WRITES];
	vrx_gring_block_t      blocks[2];
	unsigned               bytes[3] = {0}, n = s->groups;
	unsigned               arenas = s->work == ALTERNATING ? 2 : 1, align = s->work == SPARSE ? 16 : 8;
	unsigned               size  = s->work == FRAGMENTS ? s->bytes / n : 5;
	bool                   block = s->policy == BULK;
	uint64_t               start = SDL_GetTicksNS();
	if (s->work == BUDGET) {
		CHECK(s->policy == FIXED || s->policy == ADAPTIVE);
		budgets(ring->uploads, r, s->policy, phase, bytes);
		r->select = SDL_GetTicksNS() - start;
		start += r->select;
	}
	if (s->work == SCALE) {
		if (s->bytes)
			CHECK(vrx_gring_alloc(ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, s->bytes, 4}}, slices));
	} else if (s->work == BUDGET) {
		for (unsigned j = 0; j < n; j++)
			CHECK(vrx_gring_alloc(ring, &(vrx_allocation_t){kinds[j % 3], 1, {0, bytes[j % 3] / CHUNKS, 256}}, slices + j));
	} else if (block) {
		for (unsigned a = 0; a < arenas; a++)
			CHECK(vrx_gring_alloc_block(ring, n / arenas, &(vrx_allocation_t){a ? VRX_ALLOC_VERTEX : VRX_ALLOC_STORAGE, 1, {0, size, align}}, blocks + a));
	} else {
		for (unsigned j = 0; j < n; j++) {
			bool vertex = (s->work == FRAGMENTS || s->work == ALTERNATING) && j % 2;
			CHECK(vrx_gring_alloc(ring, &(vrx_allocation_t){vertex ? VRX_ALLOC_VERTEX : VRX_ALLOC_STORAGE, 1, {0, size, align}}, slices + j));
		}
	}
	uint64_t allocated = SDL_GetTicksNS();
	if (s->work == SCALE) {
		if (s->bytes)
			memset(slices[0].cpu_ptr, seed, s->bytes);
	} else if (block) {
		for (unsigned a = 0; a < arenas; a++)
			for (unsigned j = 0; j < n / arenas; j++)
				memset((uint8_t *)blocks[a].first.cpu_ptr + j * blocks[a].stride, seed + j * arenas + a, size);
	} else {
		for (unsigned j = 0; j < n; j++)
			memset(slices[j].cpu_ptr, j + seed, slices[j].destination.byte_size);
	}
	r->reserve = allocated - start;
	r->fill    = SDL_GetTicksNS() - allocated;
}

static void placement(const series_t *s, vrx_backend_t *b, observation_t *r)
{
	vrx_upload_plan_t *p       = b->ring.uploads;
	uint64_t           start   = SDL_GetTicksNS();
	bool               pack    = s->policy == PACK || profitable(p, s->work == GRID ? 4096 * 16 : 0);
	uint64_t           decided = SDL_GetTicksNS();
	r->select                  = decided - start;
	if (pack) {
		CHECK(!p->partitioned && p->used.count <= WRITES);
		r->repacked = p->used.useful;
		if (s->work == ALTERNATING)
			r->repacked = 8 * WRITES;
		r->scratch = pack_producers(&b->ring);
		r->repack  = SDL_GetTicksNS() - decided;
	}
}

/* The geometry and matrix oracle rebuilds the input in logical order.
 * Instance indices follow stable phase, material, then submission order. */
static void check_draw(const series_t *s, vrx_backend_t *b, const uint8_t *data)
{
	grid_t          grid         = dimensions(s);
	unsigned        n            = grid.cols * grid.rows;
	const uint32_t *records      = (const uint32_t *)(data + n * 130);
	unsigned        offsets[256] = {0};
	scene_t         order        = s->scene;
#ifdef VRX_BENCH_REPLAY
	if (sweep)
		order = IDENTICAL;
#endif
	for (unsigned j = 0; j < n; j++) {
		uint8_t v[60], i[6], m[64];
		triangle(v, i, j);
		matrix(m, grid, j);
		CHECK(!memcmp(data + 60 * j, v, 60) && !memcmp(data + 60 * n + 6 * j, i, 6) && !memcmp(data + 66 * n + 64 * j, m, 64));
		offsets[s->scene == PHASES ? j % 4 : material_id(order, j)]++;
	}
	unsigned total = 0;
	for (unsigned j = 0; j < 256; j++) {
		unsigned count = offsets[j];
		offsets[j]     = total;
		total += count;
	}
	for (unsigned j = 0; j < n; j++) {
		unsigned        rank  = offsets[s->scene == PHASES ? j % 4 : material_id(order, j)]++;
		const uint32_t *entry = records + 4 * rank;
		CHECK(entry[0] == b->ring.frame_index * (b->ring.uploads->limits.storage_bytes / 64) + j && !(entry[1] | entry[2] | entry[3]));
	}
}

static void readback(const series_t *s, vrx_backend_t *b, const observation_t *r, unsigned seed, bool reference)
{
	bool rendering = s->work == GEOMETRY || s->work == GRID;
	if (rendering) {
#ifdef VRX_BENCH_REPLAY
		bool first = sweep ? sdl_pair == reverse_order : s->policy == (reverse_order ? STATIC_MESH : FULL);
#else
		bool first = s->policy != STATIC_MESH;
#endif
		verify(device, target, download, s->scene, dimensions(s), reference && first);
	}
	if (!r->stats.transferred_bytes)
		return;
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	unsigned offset[3], pos = 0;
	for (unsigned a = 0; a < 3; a++) {
		offset[a] = pos;
		if (s->policy == STATIC_MESH && a < 2) {
			SDL_DownloadFromGPUBuffer(pass, &(SDL_GPUBufferRegion){native[a], 0, meshes[a].byte_size}, &(SDL_GPUTransferBufferLocation){download, pos});
			pos += meshes[a].byte_size;
		} else if (r->used[a]) {
			unsigned bytes = s->work == SPARSE ? 16 * WRITES : r->used[a];
			download_buffer(b, pass, download, a, bytes, pos);
			pos += bytes;
		}
	}
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const uint8_t *data = SDL_MapGPUTransferBuffer(device, download, false);
	CHECK(data);
	if (rendering)
		check_draw(s, b, data);
	else if (s->work == SCALE) {
		for (unsigned j = 0; j < s->bytes; j++)
			CHECK(data[j] == (uint8_t)seed);
	} else {
		unsigned cursor[3] = {0};
		for (unsigned j = 0; j < s->groups; j++) {
			unsigned       a      = s->work == BUDGET ? j % 3 : (s->work == ALTERNATING || s->work == FRAGMENTS) && j % 2 ? 0 :
			                                                                                                                2;
			unsigned       bytes  = s->work == BUDGET ? r->used[a] / CHUNKS : s->work == FRAGMENTS ? s->bytes / s->groups :
			                                                                                         5;
			unsigned       stride = s->work == SPARSE ? 16 : vrx_transfer_bytes(bytes);
			const uint8_t *dst    = data + offset[a] + cursor[a];
			for (unsigned k = 0; k < stride; k++)
				CHECK(dst[k] == (k < bytes ? (uint8_t)(seed + j) : k < 8 ? 0 :
				                                                           0xcd));
			cursor[a] += stride;
		}
	}
	SDL_UnmapGPUTransferBuffer(device, download);
}

static void report(const series_t *s, const observation_t *r, int sample)
{
	const vrx_compile_stats_t *t = &r->stats;
	const vrx_frame_limits_t  *l = &s->limits;
	printf("frame=%u ", ++number);
#ifdef VRX_BENCH_REPLAY
	printf("path=%s pipelines=%u materials=%u samplers=%" PRIu64 " buffers=%" PRIu64 " ", sdl_pair ? "sdl" : "vrx", t->pipeline_changes, t->material_changes, t->sampler_changes, t->buffer_changes);
#ifdef VRX_BENCH_VALIDATION
	const char *labels[] = {"upload", "pass", "bind", "draw"};
	for (unsigned i = 0; i < COST_COUNT; i++)
		printf("%s_count=%u %s_ns=%" PRIu64 " ", labels[i], r->cost.count[i], labels[i], r->cost.ns[i]);
#endif
#endif
	printf("scene=%s policy=%s mode=%s sample=%d groups=%u staging_B=%u vertex_B=%u index_B=%u storage_B=%u"
	       " direct=%u failures=%u occupied_B=%u high_B=%u scratch_B=%u repacked_B=%u"
	       " vertex_used=%u index_used=%u storage_used=%u vertex_budget=%u index_budget=%u storage_budget=%u"
	       " input=%u draws=%u instances=%" PRIu64 " requests=%u copies=%u useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%u"
	       " reserve_ns=%" PRIu64 " fill_ns=%" PRIu64 " record_ns=%" PRIu64 " select_ns=%" PRIu64 " repack_ns=%" PRIu64 " compile_ns=%" PRIu64
	       " allocate_ns=%" PRIu64 " instance_ns=%" PRIu64 " copy_ns=%" PRIu64 " cpu_ns=%" PRIu64 " wait_ns=%" PRIu64 " validation_ns=%" PRIu64
	       " replay_ns=%" PRIu64 " submit_ns=%" PRIu64 " completion_wait_ns=%" PRIu64 " latency_ns=%" PRIu64 " interval_ns=%" PRIu64 "\n",
	s->name, policies[s->policy], latency ? "latency" : "throughput", sample, s->groups, l->staging_bytes, l->vertex_bytes, l->index_bytes, l->storage_bytes,
	r->direct, r->failures, r->occupied, r->high, r->scratch, r->repacked, r->used[0], r->used[1], r->used[2], r->budget[0], r->budget[1], r->budget[2],
	t->input_draws, t->emitted_draws, t->instances, t->requested_copies, t->emitted_copies, t->useful_bytes, t->transferred_bytes, t->peak_bytes + r->scratch, t->t1_bytes, r->t2,
	r->reserve, r->fill, r->record, r->select, r->repack, r->compile, t->allocate_ns, t->instance_ns, t->copy_ns, r->cpu, r->backend.wait, r->backend.validate,
	r->backend.replay, r->backend.submit, r->wait, r->latency, r->interval);
}

static void measure(const series_t *s, vrx_backend_t *b)
{
	vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_OPAQUE}};
#ifdef VRX_BENCH_REPLAY
	if (sweep)
		phases[0].order = VRX_PHASE_STRICT;
#endif
	const vrx_pass_desc_t  pass                               = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}}, .phases = phases, .phase_count = s->scene == PHASES ? 4 : 1};
	const vrx_frame_desc_t desc                               = {&pass, 1};
	vrx_upload_plan_t     *p                                  = b->ring.uploads;
	observation_t          results[CHECKS + WARMUP + SAMPLES] = {0};
	uint64_t               previous                           = 0;
	for (int k = -CHECKS - WARMUP; k < SAMPLES; k++) {
		observation_t *r         = results + (k + CHECKS + WARMUP);
		bool           reference = k == -CHECKS - WARMUP;
		unsigned       seed = k + 11, phase = (unsigned)(k + 8) % 4;
		upload_times = (upload_times_t){0};
#ifdef VRX_BENCH_REPLAY
		direct_sdl = sdl_pair && !reference;
#endif
		uint64_t start = SDL_GetTicksNS();
		CHECK(vrx_backend_begin(b));
		if (reference && s->work == SPARSE)
			prime(b, device);
		CHECK(vrx_frame_begin(&frame, b->resources, &b->ring, &desc));
		if (s->work == GRID || s->work == GEOMETRY)
			draw(s, b, r);
		else
			produce(s, b, r, seed, phase);
		if (!reference && (s->policy == CONDITIONAL || s->policy == PACK))
			placement(s, b, r);
		uint64_t begin = SDL_GetTicksNS();
		CHECK(vrx_frame_compile(&frame, &list, reference ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
		r->compile = SDL_GetTicksNS() - begin;
		CHECK(vrx_backend_submit(b, &list));
		uint64_t submitted = SDL_GetTicksNS();
		r->backend         = upload_times;
#ifdef VRX_BENCH_VALIDATION
		r->cost = vrx_validation_cost;
#endif
		if (latency) {
			CHECK(SDL_WaitForGPUFences(device, true, &((vrx_sdlgpu_state_t *)b->state)->fences[b->ring.frame_index], 1));
			r->latency = SDL_GetTicksNS() - start;
			r->wait    = upload_times.wait;
		} else if (k >= 0)
			r->interval = submitted - previous;
		previous  = submitted;
		r->stats  = list.stats;
		r->t2     = list.head;
		r->cpu    = b->cpu_frame_ns;
		r->high   = p->used.staging;
		r->direct = p->partitioned;
		for (unsigned a = 0; a < 3; a++) {
			r->used[a] = p->used.destination[a];
			if (p->partitioned) {
				if (s->work != BUDGET)
					r->budget[a] = vrx_frame_capacity(&p->limits, a);
				CHECK(r->used[a] <= r->budget[a]);
				r->occupied += r->used[a];
			}
		}
		if (!p->partitioned)
			r->occupied = r->high;
#ifdef VRX_BENCH_MEMORY
		unsigned id = number + (k + CHECKS + WARMUP) + 1;
		sample_memory(id, b->ring.frame_index, list.capacity, 0);
		if (k == SAMPLES - 1) {
			CHECK(SDL_WaitForGPUIdle(device));
			sample_memory(id, b->ring.frame_index, list.capacity, 1);
		}
#endif
		if (k < -WARMUP || k == SAMPLES - 1 || (s->work == BUDGET && k < 0))
			readback(s, b, r, seed, reference);
	}
	for (int k = -CHECKS - WARMUP; k < SAMPLES; k++)
		report(s, &results[k + CHECKS + WARMUP], k);
}

static void initialize(vrx_backend_t *b, const vrx_frame_limits_t *limits)
{
	CHECK(vrx_sdlgpu_init(b, device, window, limits));
	*vrx_sdlgpu_views(b) = (vrx_sdlgpu_views_t){graphics, graphics[1].pipeline ? 2 : 1, materials, MATERIALS, target};
}

#ifndef VRX_BENCH_MEMORY
static void run(series_t s)
{
	vrx_backend_t backend;
	initialize(&backend, &s.limits);
	if (s.work == BUDGET) {
		vrx_upload_plan_t *p = backend.ring.uploads;
		CHECK(!p->order);
		p->order = calloc(s.limits.max_uploads, sizeof(*p->order));
		CHECK(p->order);
	}
	measure(&s, &backend);
	CHECK(vrx_backend_fini(&backend));
}

#endif

static void geometry(void)
{
	vrx_backend_t      b;
	vrx_frame_limits_t limits = {15 * MIB, 6 * MIB, MIB, 8 * MIB, MAX_INPUT + 3};
	initialize(&b, &limits);
	prefill(&b);
#ifdef VRX_BENCH_REPLAY
#ifdef VRX_BENCH_MEMORY
	void *layer = dlopen(getenv("VRX_LAYER"), RTLD_NOW | RTLD_NOLOAD);
	CHECK(layer);
	sample_memory = dlsym(layer, "vrx_memory_sample");
	CHECK(sample_memory);
	sample_memory(0, 0, list.capacity, 1);
#else
	for (unsigned j = 0; j <= UNIQUE; j++)
		for (unsigned k = 0; k < 2; k++)
			measure(&(series_t){names[j], GEOMETRY, k ^ reverse_order, 0, 1, j, limits}, &b);
#endif
#ifndef VRX_BENCH_VALIDATION
	if (!latency) {
		sweep                     = true;
		const grid_t  sizes[]     = {{100, 10}, {200, 50}, {250, 100}, {250, 200}, {300, 250}, {400, 250}};
		const char   *states[]    = {"fixed", "geometry", "material", "pipeline"};
		const scene_t scenes[]    = {IDENTICAL, UNIQUE, MATERIAL, IDENTICAL};
		bool          repeat_peak = false;
#ifdef VRX_BENCH_MEMORY
		repeat_peak = getenv("VRX_INTEGRATED") != NULL;
#endif
		unsigned blocks = repeat_peak ? 8 : SDL_arraysize(sizes);
		for (unsigned g = 0; g < blocks; g++) {
			sweep_grid = repeat_peak ? sizes[SDL_arraysize(sizes) - 1] :
			                           sizes[reverse_order ? SDL_arraysize(sizes) - 1 - g : g];
			for (unsigned j = 0; j < 4; j++) {
				replay_state = j;
				for (unsigned k = 0; k < 2; k++) {
					sdl_pair = k ^ reverse_order;
					measure(&(series_t){states[j], GEOMETRY, FULL, 0, 1, scenes[j], limits}, &b);
				}
			}
		}
		sdl_pair = sweep = false;
	}
#endif
#else
	for (unsigned j = 0; j < SDL_arraysize(names); j++) {
		for (unsigned p = FULL; p <= STATIC_MESH; p++)
			measure(&(series_t){names[j], GEOMETRY, p, 0, 1, j, limits}, &b);
	}
#endif
	for (unsigned a = 0; a < 2; a++)
		CHECK(vrx_buffer_release(b.resources, meshes[a].buffer));
	CHECK(vrx_backend_fini(&b));
#ifdef VRX_BENCH_MEMORY
	dlclose(layer);
#endif
	for (unsigned a = 0; a < 2; a++)
		SDL_ReleaseGPUBuffer(device, native[a]);
}

#ifdef VRX_BENCH_MEMORY
#include "vrx_gpu_cycle.h"
#endif

static void experiments(void)
{
#ifdef VRX_BENCH_MEMORY
	for (unsigned i = 0; i < 2; ++i)
		cycle_control(i ^ reverse_order);
#elif defined(VRX_BENCH_REPLAY)
	run((series_t){"sparse", SPARSE, SHARED, 0, WRITES, UNIQUE, {2 * MIB, 256 * 1024, 2 * MIB, 512 * 1024, WRITES}});
#else
	const unsigned volumes[] = {0, 1, 4, 16, 32, 64};
	for (unsigned j = 0; j < SDL_arraysize(volumes); j++)
		run((series_t){"volume", SCALE, SHARED, volumes[j] * MIB, 1, 0, {64 * MIB, MIB, MIB, 64 * MIB, WRITES}});
	const char    *patterns[]   = {"contiguous", "sparse", "interleaved", "grid", "grid", "grid"};
	const unsigned groups[]     = {WRITES, WRITES, WRITES, 4, 64, 1024};
	const unsigned threshold    = 832 * 1024;
	const unsigned capacities[] = {threshold - 256, threshold, threshold + 256, MIB, MIB, 2 * MIB, 2 * MIB};
	const policy_t policies[]   = {SHARED, DIRECT, DIRECT, DIRECT, BULK, SHARED, CONDITIONAL};
	for (unsigned j = 0; j < SDL_arraysize(patterns); j++) {
		for (unsigned c = 0; c < SDL_arraysize(capacities); c++) {
			vrx_frame_limits_t limits = {capacities[c], 256 * 1024, c >= 5 ? 2 * MIB : 64 * 1024, 512 * 1024, WRITES};
			run((series_t){patterns[j], j < 3 ? SMALL + j : GRID, policies[c], 0, groups[j], UNIQUE, limits});
		}
	}
	const unsigned sizes[] = {65536, MIB, 8 * MIB}, runs[] = {4, 16, 64, 128, 1024};
	for (unsigned j = 0; j < SDL_arraysize(sizes); j++)
		for (unsigned k = 0; k < SDL_arraysize(runs); k++)
			for (unsigned p = SHARED; p <= PACK; p++)
				run((series_t){"fragments", FRAGMENTS, p, sizes[j], runs[k], 0, {16 * MIB, 8 * MIB, MIB, 8 * MIB, WRITES}});
	for (unsigned p = FIXED; p <= ADAPTIVE; p++)
		run((series_t){"budget", BUDGET, p, 0, 3 * CHUNKS, 0, {3 * MIB, 2 * MIB, 2 * MIB, 2 * MIB, 3 * CHUNKS}});
#endif
}

int main(int argc, char **argv)
{
	CHECK(argc == 2 && (!strcmp(argv[1], "latency") || !strcmp(argv[1], "throughput")));
	latency = !strcmp(argv[1], "latency");
	CHECK(SDL_Init(SDL_INIT_VIDEO));
	window = SDL_CreateWindow("VRX GPU scaling", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	CHECK(window && device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
	CHECK(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
	target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
	                                        .type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1});
	download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){
	                                               .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 64 * MIB});
	CHECK(target && download);
	graphics[0] = (vrx_sdlgpu_pipeline_t){pipeline(device, window), {1, 64, 64}};
#ifdef VRX_BENCH_REPLAY
	graphics[1]   = (vrx_sdlgpu_pipeline_t){pipeline(device, window), {1, 64, 64}};
	reverse_order = getenv("REVERSE") != NULL;
#endif
	SDL_GPUTextureSamplerBinding pairs[MATERIALS];

	create_materials(device, pairs, materials);

	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, MAX_INPUT, MAX_INPUT * sizeof(vrx_gcmd_indexed_t)}));

	vrx_t2cmd_list_init(&list);
	geometry();
#ifndef VRX_BENCH_MEMORY
	experiments();
#endif
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
#ifdef VRX_BENCH_MEMORY
	printf("teardown=vrx rss_B=%lu\n", resident_bytes());
	experiments();
#endif
	SDL_ReleaseGPUGraphicsPipeline(device, graphics[0].pipeline);
#ifdef VRX_BENCH_REPLAY
	SDL_ReleaseGPUGraphicsPipeline(device, graphics[1].pipeline);
#endif
	for (unsigned j = 0; j < MATERIALS; j++)
		SDL_ReleaseGPUTexture(device, pairs[j].texture);
	SDL_ReleaseGPUSampler(device, pairs[0].sampler);
	SDL_ReleaseGPUTransferBuffer(device, download);
	SDL_ReleaseGPUTexture(device, target);
	SDL_ReleaseWindowFromGPUDevice(device, window);
#ifdef VRX_BENCH_MEMORY
	printf("teardown=resources rss_B=%lu\n", resident_bytes());
#endif
	SDL_DestroyGPUDevice(device);
#ifdef VRX_BENCH_MEMORY
	printf("teardown=device rss_B=%lu\n", resident_bytes());
#endif
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}
