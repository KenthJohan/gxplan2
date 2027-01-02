#include "scene.h"
#include "../support/gpu/vrx_gpu_rss.h"
#include <inttypes.h>
#include <time.h>

#if defined(VRX_BENCH_RECORDING) && defined(VRX_BENCH_NO_COMPILER_TIMERS)
Observation *measuring;
#endif

#ifdef VRX_PAIRED_END
enum { SAMPLES = 1500 };
#else
enum { SAMPLES = 101 };
#endif
enum { WARM = 5,
	TOTAL   = WARM + 2 * SAMPLES };

static uint64_t monotonic(void)
{
	struct timespec t;
	REQUIRE(!clock_gettime(CLOCK_MONOTONIC, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static uint64_t cpu_time(void)
{
	struct timespec t;
	REQUIRE(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

#include "draws.h"

static void prepare(SceneInput *s, Frame *f)
{
	if (f->world) {
		Sample sample = {0};
		update(f->world, &sample);
		project(f, &sample);
		REQUIRE(f->count == s->count);
	} else {
		grid_t grid = s->count == 1000 ? (grid_t){40, 25} : s->count == 10000 ? (grid_t){125, 80} :
		                                                                        (grid_t){400, 250};
		for (unsigned j = 0; j < s->count; j++) {
			Instance *i = s->items + j;
			i->binding  = (Binding){s->kind == UNIQUE_MESH ? j : s->kind == MIXED && j < s->count / 5 ? j + 1 :
			                                                                                            0,
            s->kind == VARIED ? (j * 2654435761u) >> 24 : 0};
			grid_matrix(i->model.m, grid, j % (grid.cols * grid.rows), 0);
		}
	}
}

static void verify(const SceneInput *s, const Renderer *r, const char *path, bool reference)
{
	static uint32_t pixels[PIXELS], expected[PIXELS];
	r->read(pixels);
	for (unsigned j = 0; j < s->count; j++) {
		const Instance *item = s->items + j;
		if (j + 100000 < s->count || (s->kind == PAINTER && !(j % 2)))
			continue;
		int      x     = (int)((item->model.m[12] + 1) * WIDTH * .5f);
		int      y     = (int)((1 - item->model.m[13] - .4f * item->model.m[5]) * HEIGHT * .5f);
		uint32_t color = 0xff000000u | (item->binding.material << 8) | (shade(item->binding.mesh) * 0x10001u);
		REQUIRE(x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT);
		if (pixels[y * WIDTH + x] != color) {
			fprintf(stderr, "slot %u (%d,%d) expected %08x got %08x\n", j, x, y, color, pixels[y * WIDTH + x]);
			exit(1);
		}
	}
	FILE *file = fopen(path, reference ? "wb" : "rb");
	REQUIRE(file);
	if (reference) {
		REQUIRE(fwrite(pixels, sizeof pixels, 1, file) == 1);
	} else {
		REQUIRE(fread(expected, sizeof expected, 1, file) == 1);
		REQUIRE(!memcmp(pixels, expected, sizeof pixels));
	}
	REQUIRE(!fclose(file));
	printf("crc=%08x\n", SDL_crc32(0, pixels, sizeof pixels));
}

#ifdef VRX_OWNERSHIP
/* Count direct heap calls linked into this executable. Shared SDL and driver
 * allocations are outside this counter. Sample only around renderer calls. */
static unsigned allocations;
void           *__real_malloc(size_t);
void           *__real_calloc(size_t, size_t);
void           *__real_realloc(void *, size_t);
int             __real_posix_memalign(void **, size_t, size_t);
void           *__wrap_malloc(size_t bytes)
{
	++allocations;
	return __real_malloc(bytes);
}
void *__wrap_calloc(size_t n, size_t bytes)
{
	++allocations;
	return __real_calloc(n, bytes);
}
void *__wrap_realloc(void *ptr, size_t bytes)
{
	++allocations;
	return __real_realloc(ptr, bytes);
}
int __wrap_posix_memalign(void **ptr, size_t align, size_t bytes)
{
	++allocations;
	return __real_posix_memalign(ptr, align, bytes);
}
#endif

#ifdef VRX_DIRECT_VULKAN
static Controls experiment(const char *name, Workload scene, int api, bool resident)
{
	Controls c = {.addressing = resident ? PACKED : SLICES};
	if (!strcmp(name, "indirect") || !strcmp(name, "single") || !strcmp(name, "instanced")) {
		REQUIRE((api == 0 || api == 5 || api == 6) && resident && (scene == REPEATED || scene == MIXED || scene == UNIQUE_MESH));
		c.indirect   = !strcmp(name, "indirect");
		c.single     = !strcmp(name, "single");
		c.addressing = SLICES;
		if (api != 5)
			c.recording = FRESH_GRAPH;
		return c;
	}
	if (!strcmp(name, "fresh") || !strcmp(name, "plan")) {
		REQUIRE(api == 0 || api == 6);
		c.recording = !strcmp(name, "fresh") ? FRESH_GRAPH : REUSED_PLAN;
		return c;
	}
	if (api == 6) {
		static const struct {
			const char     *name;
			vkx_placement_t placement;
		} policies[] = {
		{"matrix-local", {VKX_LOCAL, VKX_STAGING}},
		{"record-local", {VKX_STAGING, VKX_LOCAL}},
		{"all-local", {VKX_LOCAL, VKX_LOCAL}},
		{"bulk-local", {VKX_COPY_LOCAL, VKX_COPY_LOCAL}},
		{"matrix-direct", {VKX_DIRECT, VKX_STAGING}},
		{"all-direct", {VKX_DIRECT, VKX_DIRECT}},
		{"bulk-direct", {VKX_COPY_DIRECT, VKX_COPY_DIRECT}},
		};
		for (unsigned i = 0; i < SDL_arraysize(policies); ++i)
			if (!strcmp(name, policies[i].name)) {
				vkx_placement_t p = policies[i].placement;
				/* Historical uncached record controls bypass read-aware selection. */
				c.placement = p.records == VKX_LOCAL || p.records == VKX_DIRECT ? p : vkx_storage_placement(p.producers, false);
				return c;
			}
	}
	if (api == 5 && !strncmp(name, "local-slices", 12)) {
		c.addressing     = SLICES;
		c.material_order = scene == ROCKS && resident;
		c.staging        = DEVICE_MAPPED;
		c.broad          = !strcmp(name, "local-slices-broad");
		c.shader         = !strcmp(name, "local-slices-shader");
		c.push           = !strcmp(name, "local-slices-push");
		REQUIRE(!strcmp(name, "local-slices") || c.broad || c.shader || c.push);
		return c;
	}
	if (!strcmp(name, "slices") || !strcmp(name, "first-index")) {
		c.addressing = !strcmp(name, "slices") ? SLICES : FIRST_INDEX;
		return c;
	}
	if (!strcmp(name, "multipass") || !strcmp(name, "reference")) {
		c.multipass = true;
		c.reference = !strcmp(name, "reference");
		return c;
	}
	if (!strcmp(name, "default"))
		return c;
	REQUIRE(resident);
	if (scene == UNIQUE_MESH) {
		REQUIRE(api == 1 || api == 5);
		REQUIRE(!strcmp(name, "base-vertex"));
		c.addressing = BASE_VERTEX;
	} else {
		REQUIRE(scene == ROCKS);
		if (!strcmp(name, "material") || !strcmp(name, "ordered-slices")) {
			if (!strcmp(name, "ordered-slices"))
				c.addressing = SLICES;
			REQUIRE(api == 1 || api == 2 || api == 5);
			c.material_order = true;
		} else {
			REQUIRE(api == 5);
			c.cache_frame    = !strcmp(name, "cache-frame") || !strcmp(name, "cached");
			c.cache_material = !strcmp(name, "cache-material") || !strcmp(name, "cached");
			c.push           = !strcmp(name, "push");
			c.shader         = !strcmp(name, "shader");
			c.slots          = !strcmp(name, "slots");
			c.broad          = !strcmp(name, "broad");
			c.host_uniform   = !strcmp(name, "host-uniform");
			if (!strcmp(name, "uncached-upload"))
				c.staging = HOST_UNCACHED;
			if (!strcmp(name, "local-upload"))
				c.staging = DEVICE_MAPPED;
			if (!strcmp(name, "local-copy"))
				c.staging = DEVICE_COPY;
			REQUIRE(c.cache_frame || c.cache_material || c.push || c.shader || c.slots || c.broad || c.host_uniform || c.staging != HOST_CACHED);
		}
	}
	return c;
}
#endif

static void drain(const SceneInput *s)
{
#if defined(VRX_DIRECT_VULKAN) && !defined(VRX_BENCH_ADDRESSING) && !defined(VRX_BENCH_RECORDING)
	if (s->controls.threaded)
		bgfx_flush();
#else
	(void)s;
#endif
	wait_device();
}

#ifdef VRX_DIRECT_VULKAN
typedef struct {
	unsigned index;
	Binding  binding;
} BindingChange;

static void apply_changes(SceneInput *s, const BindingChange *frame)
{
	for (unsigned j = 0; j < s->count / 100; j++)
		s->items[frame[j].index].binding = frame[j].binding;
}

/* A hundred steps update every slot once, advancing every mesh by one.
 * Capture the first projection and the exact changed bindings for the
 * entire run. Check reconstructed input against each Flecs projection. */
static BindingChange *capture(SceneInput *s, Frame *f, unsigned total)
{
	size_t         bytes    = s->count * sizeof(*s->items);
	unsigned       changes  = s->count / 100;
	BindingChange *trace    = malloc((total - 1) * changes * sizeof(*trace));
	Instance      *first    = malloc(bytes);
	SceneInput     previous = *s;
	previous.items          = malloc(bytes);
	REQUIRE(first && previous.items && trace);
	prepare(s, f);
	memcpy(first, s->items, bytes);
	memcpy(previous.items, first, bytes);
	for (unsigned k = 1; k < total; k++) {
		prepare(s, f);
		BindingChange *frame = trace + (k - 1) * changes;
		unsigned       n     = 0;
		for (unsigned j = 0; j < s->count; j++) {
			Binding b = s->items[j].binding;
			if (previous.items[j].binding.mesh == b.mesh)
				continue;
			REQUIRE(n < changes);
			frame[n++] = (BindingChange){j, b};
		}
		REQUIRE(n == changes);
		apply_changes(&previous, frame);
		REQUIRE(!memcmp(previous.items, s->items, bytes));
	}
	check_world(f->world);
	memcpy(s->items, first, bytes);
	free(previous.items);
	free(first);
	return trace;
}
#endif

int main(int argc, char **argv)
{
	bool     timed = false, audit = false;
	unsigned total = TOTAL;
#ifdef VRX_DIRECT_VULKAN
#ifdef VRX_BENCH_ADDRESSING
	REQUIRE(argc == 11 || argc == 12);
	const char *layout = argc == 12 ? argv[--argc] : "strict";
#endif
	bool extended = argc == 12;
	bool recorded = extended && !strcmp(argv[11], "recorded");
	REQUIRE(argc == 8 || argc == 11 || recorded || (extended && !strcmp(argv[11], "live")));
	timed = !strcmp(argv[7], "time");
	if (extended) {
		--argc;
		if (timed)
			total = WARM + 2 * 1501;
	}
	bool probe = !strcmp(argv[7], "probe");
	audit      = !strcmp(argv[7], "audit") || probe;
	if (probe)
		total = VRX_FRAMES_IN_FLIGHT + 1;
	if (!timed && !audit) {
		REQUIRE(!strcmp(argv[7], "validate"));
		total = VRX_FRAMES_IN_FLIGHT + 1;
	}
#else
	REQUIRE(argc == 6);
#endif
	int which = atoi(argv[1]);
#if defined(VRX_BENCH_ADDRESSING) || defined(VRX_BENCH_RECORDING)
	REQUIRE(which == 0 || which == 6);
	const Renderer *r = which == 0 ? &vrx_renderer : &native_renderer;
#elif defined(VRX_OWNERSHIP)
	REQUIRE(which == 0 || which == 3 || which == 4);
	const Renderer *r = which == 0 ? &vrx_renderer : which == 3 ? &explicit_renderer :
	                                                              &managed_renderer;
#elif defined(VRX_DIRECT_VULKAN)
	REQUIRE(which == 0 || which == 1 || which == 2 || which == 5 || which == 6);
	const Renderer *r = which == 6 ? &native_renderer : which == 5 ? &vulkan_renderer :
	                                                    which == 2 ? &bgfx_renderer :
	                                                    which == 1 ? &direct_renderer :
	                                                                 &vrx_renderer;
#else
	REQUIRE(which >= 0 && which < 3);
	const Renderer *r = ((const Renderer *[]){&vrx_renderer, &direct_renderer, &bgfx_renderer})[which];
#endif
	enum { MATCHED,
		RESIDENT,
		AUTOMATIC,
		BINNED };
	int mode = atoi(argv[3]);
	REQUIRE(mode >= MATCHED && mode <= BINNED);
	REQUIRE(which == 0 || which == 6 || mode == MATCHED || mode == RESIDENT);
	SceneInput s = {.kind = atoi(argv[2]), .resident = mode == RESIDENT || mode == BINNED, .batch = mode != MATCHED, .binned = mode == BINNED};
	REQUIRE(s.kind <= MIXED);
	s.controls.addressing = s.resident ? PACKED : SLICES;
#ifdef VRX_DIRECT_VULKAN

	s.controls       = experiment(argv[6], s.kind, which, s.resident);
	s.controls.audit = audit;
#ifdef VRX_BENCH_RECORDING
	/* Only the current instrumented SDL explicit process writes the
	 * comparison stream. All other builds and paths must read that file. */
	s.controls.audit = !timed;
	if (!timed && mode != MATCHED)
		open_stream(argv[4], getenv("VRX_WRITE_STREAM") != NULL);
#endif
#ifdef VRX_BENCH_ADDRESSING
	select_replay(s.controls.addressing);
	if (!strcmp(layout, "dynamic")) {
		REQUIRE(mode == AUTOMATIC);
		s.binned          = true;
		s.controls.layout = DYNAMIC_BINS;
	} else if (!strcmp(layout, "handles"))
		s.controls.layout = ALTERNATE_HANDLES;
	else if (!strcmp(layout, "widths"))
		s.controls.layout = ALTERNATE_WIDTHS;
	else
		REQUIRE(!strcmp(layout, "fixed") || !strcmp(layout, "strict"));
	if (audit && mode != MATCHED)
		open_stream(argv[4], !which && s.controls.addressing == SLICES);
#endif
	if (s.controls.single)
		s.batch = false;
	if (argc == 11) {
		s.controls.workers  = atoi(argv[9]);
		s.controls.threaded = atoi(argv[10]);
		REQUIRE(s.controls.workers <= LANES && (!s.controls.threaded || which == 2));
	}
#endif
	REQUIRE(!atoi(argv[5]) || (!which && mode == MATCHED));
	World world;
	Frame f = {0};
	s.count = argc == 11 ? atoi(argv[8]) : 10000;
	REQUIRE(s.count == 1000 || s.count == 10000 || s.count == 100000 || s.count == 1000000 || s.count == 50000);
	if (argc == 11) {
		REQUIRE((s.kind == ROCKS) == (s.count == 50000) || s.kind == UNIQUE_MESH);
	}
	if (s.kind == ROCKS || s.kind == PAINTER) {
		world_init(&world, (Config){.scene = s.kind == ROCKS ? ASTEROIDS : UI, .workers = 1});
		f.world = &world;
		s.count = world.count;
	}
	s.meshes     = s.kind == ROCKS ? MESHES : s.kind == PAINTER ? 1 :
	                                          s.kind == MIXED   ? s.count / 5 + 1 :
	                                                              s.count;
	s.vertices_B = s.meshes * 60;
	s.indices_B  = (s.meshes * 6 + 3) & ~3u;
#ifdef VRX_BENCH_ADDRESSING
	if (s.controls.layout == ALTERNATE_WIDTHS)
		s.indices_B = s.meshes * 12;
#endif
	f.instances = s.items = calloc(s.count, sizeof(Instance));
	s.vertices            = malloc(s.vertices_B);
	s.indices             = calloc(1, s.indices_B);
	REQUIRE(s.items && s.vertices && s.indices);
	for (unsigned j = 0; j < s.meshes; j++) {
		float    c          = shade(j) / 255.f;
		vertex_t triangle[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
		memcpy(s.vertices + 3 * j, triangle, sizeof triangle);
#ifdef VRX_BENCH_ADDRESSING
		if (s.controls.layout == ALTERNATE_WIDTHS) {
			/* Material sort visits mesh 0,10,...,990,1,11,... */
			if ((j / TEXTURES) % 2)
				memcpy(s.indices + 6 * j, (uint32_t[]){0, 1, 2}, 12);
			else
				memcpy(s.indices + 6 * j, (uint16_t[]){0, 1, 2}, 6);
			continue;
		}
#endif
		memcpy(s.indices + 3 * j, (uint16_t[]){0, 1, 2}, 6);
	}
#ifdef VRX_DIRECT_VULKAN
	/* Capture projected inputs only. Rebuild bins and scatter into the
	 * selected slot inside render_vrx on every measured frame. */
	if (extended)
		REQUIRE(s.kind == ROCKS && !s.controls.workers);
	BindingChange *trace = recorded ? capture(&s, &f, total) : NULL;
#endif
	unsigned samples_per_window = (total > WARM) ? (total - WARM) / 2 : SAMPLES;
	uint64_t start              = SDL_GetTicksNS();
#ifdef VRX_OWNERSHIP
	allocations = 0;
#endif
	if (s.controls.workers)
		s.pool = pool_create(s.controls.workers);
#ifdef VRX_BENCH_RECORDING
	/* Match the sample, color and plan identities consumed before the
	 * first graph frame. Keep actual handle and upload generations in T2. */
	if (s.controls.audit && !s.controls.recording)
		for (unsigned j = 0; j < MATERIALS + 2; j++)
			REQUIRE(vrx_texture_identity().id);
#endif
	if (s.controls.recording)
		for (unsigned j = 0; j < MATERIALS; j++)
			s.samples[j] = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	r->init(&s);
	drain(&s);
	uint64_t setup = SDL_GetTicksNS() - start;
#ifdef VRX_OWNERSHIP
	unsigned setup_calls = allocations, warm_calls = 0, steady_calls = 0;
#endif
	Observation samples[total];
	memset(samples, 0, sizeof(samples));
	uint64_t window_start = 0, window_cpu = 0, window_end = 0;
	for (unsigned k = 0; k < total; k++) {
		Observation *o = samples + k;
		if (k == WARM) {
			window_start = monotonic();
			window_cpu   = cpu_time();
		}
		if (k == WARM + samples_per_window) {
			drain(&s);
			window_cpu = cpu_time() - window_cpu;
			window_end = monotonic();
		}
		uint64_t cpu = cpu_time();
		start        = SDL_GetTicksNS();
#ifdef VRX_DIRECT_VULKAN
		if (trace) {
			if (k)
				apply_changes(&s, trace + (k - 1) * (s.count / 100));
		} else
#endif
			prepare(&s, &f);
		o->prepare     = SDL_GetTicksNS() - start;
		o->prepare_cpu = cpu_time() - cpu;
		cpu            = cpu_time();
		start          = SDL_GetTicksNS();
#ifdef VRX_OWNERSHIP
		allocations = 0;
#endif
#ifdef VRX_DIRECT_VULKAN
		measuring = o;
#endif
		r->render(&s, o);
#ifdef VRX_DIRECT_VULKAN
		measuring = NULL;
#endif
		o->wall = SDL_GetTicksNS() - start;
		o->cpu  = cpu_time() - cpu;
#ifdef VRX_OWNERSHIP
		if (k < WARM)
			warm_calls += allocations;
		else
			steady_calls += allocations;
#endif
		if (k == 0 || k >= WARM + samples_per_window) {
			drain(&s);
			o->latency = SDL_GetTicksNS() - start;
		}
		bool wrap = audit && s.kind == ROCKS && (k == 48 || k == 49 || k == 98 || k == 99);
#ifdef VRX_BENCH_RECORDING
		if (!timed && mode != MATCHED)
			o->buffers = check_buffers(&s);
#endif
		if (!timed && (wrap || k == 0 || k == WARM + samples_per_window - 1 || k == total - 1)) {
			if (f.world)
				check_world(f.world);
			char path[4096];
			REQUIRE(snprintf(path, sizeof path, "%s-%u", argv[4], k) < (int)sizeof path);
#ifdef VRX_DIRECT_VULKAN
			printf("image=%u ", k + 1);
#endif
			verify(&s, r, path, atoi(argv[5]));
		}
	}
	drain(&s);
#ifdef VRX_BENCH_RECORDING
	if (!timed && mode != MATCHED)
		close_stream();
#endif
#ifdef VRX_BENCH_ADDRESSING
	if (audit && mode != MATCHED)
		close_stream();
	printf("first_index=%u ", s.controls.addressing == FIRST_INDEX);
#endif
#ifdef VRX_OWNERSHIP
	printf("setup_calls=%u warm_calls=%u steady_calls=%u ", setup_calls, warm_calls, steady_calls);
#endif
#ifdef VRX_DIRECT_VULKAN
	if (argc == 11)
		printf("vk_peak_B=%" PRIu64 " window_start=%" PRIu64 " window_end=%" PRIu64 " window_cpu=%" PRIu64 " ", peak_device_bytes(), window_start, window_end, window_cpu);
#else
	(void)window_start;
	(void)window_end;
#endif
	printf("plan_ns=%" PRIu64 " ", plan_ns);
	printf("setup_ns=%" PRIu64 " rss_B=%lu vk_B=%" PRIu64 "\n", setup, resident_bytes(), retained_device_bytes());
	for (unsigned k = 0; k < total; k++) {
		Observation o = samples[k];
#ifdef VRX_BENCH_RECORDING
		printf("packets=%u requests=%u useful_B=%u checked_B=%u ", o.packets, o.requests, o.useful, o.buffers);
		printf("resolve_ns=%" PRIu64 " gather_ns=%" PRIu64 " packet_ns=%" PRIu64 " partition_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64 " allocate_ns=%" PRIu64 " copy_ns=%" PRIu64 " ",
		o.resolve, o.gather, o.validate_packets, o.partition, o.sort, o.batch, o.allocate, o.copy);
		printf("expand_ns=%" PRIu64 " schedule_ns=%" PRIu64 " dependencies_ns=%" PRIu64 " hazards_ns=%" PRIu64 " instantiate_ns=%" PRIu64 " ",
		o.expand, o.schedule, o.dependencies, o.hazards, o.instantiate);
#endif
#ifdef VRX_DIRECT_VULKAN
		if (s.controls.indirect)
			printf("argument_ns=%" PRIu64 " ", o.argument_ns);
		printf("instance_ns=%" PRIu64 " host_regions=%u host_B=%u direct_regions=%u direct_B=%u staging_flags=%u storage_flags=%u ",
		o.instance, o.uploads.host_regions, o.uploads.host_bytes, o.uploads.direct_regions, o.uploads.direct_bytes, o.staging_flags, o.storage_flags);
		printf("emit_ns=%" PRIu64 " validation_ns=%" PRIu64 " replay_ns=%" PRIu64 " wait_ns=%" PRIu64 " digest=%" PRIu64 " ", o.emit, o.validate, o.replay, o.wait, o.digest);
#endif
		printf("frame=%u prepare_ns=%" PRIu64 " prepare_cpu_ns=%" PRIu64 " begin_ns=%" PRIu64 " pack_ns=%" PRIu64 " record_ns=%" PRIu64 " compile_ns=%" PRIu64 " submit_ns=%" PRIu64 " wall_ns=%" PRIu64 " cpu_ns=%" PRIu64 " latency_ns=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%" PRIu64 " peak_B=%" PRIu64 " draws=%u\n",
		k + 1, o.prepare, o.prepare_cpu, o.begin, o.pack, o.record, o.compile, o.submit, o.wall, o.cpu, o.latency, o.t1, o.t2, o.peak, o.draws);
	}
	r->fini();
	if (s.pool)
		pool_destroy(s.pool);
	if (f.world)
		world_fini(f.world);
#ifdef VRX_DIRECT_VULKAN
	free(trace);
#endif
	free(s.items);
	free(s.vertices);
	free(s.indices);
}
