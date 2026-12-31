#include "scene.h"
#include "plan.h"
#include "device.h"

extern uint64_t peak_device_bytes(void);
extern uint64_t retained_device_bytes(void);

static uint64_t ns(clockid_t clock)
{
	struct timespec t;
	assert(!clock_gettime(clock, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static uint64_t                         now(void) { return ns(CLOCK_MONOTONIC); }
static uint64_t                         waited;
extern __typeof__(SDL_WaitForGPUFences) __real_SDL_WaitForGPUFences;
extern __typeof__(vkWaitForFences)      __real_vkWaitForFences;
bool                                    __wrap_SDL_WaitForGPUFences(SDL_GPUDevice *d, bool all, SDL_GPUFence *const *fences, Uint32 count)
{
	uint64_t start = now();
	bool     ok    = __real_SDL_WaitForGPUFences(d, all, fences, count);
	waited += now() - start;
	return ok;
}
VkResult __wrap_vkWaitForFences(VkDevice d, uint32_t count, const VkFence *fences, VkBool32 all, uint64_t timeout)
{
	uint64_t start  = now();
	VkResult result = __real_vkWaitForFences(d, count, fences, all, timeout);
	waited += now() - start;
	return result;
}

/* Manhattan distance to moving wave sources. The dense control pays
 * for more sources, all of which participate in the height calculation. */
static void terrain(bool cpu, unsigned step, uint32_t out[CELLS])
{
	int sx[1024], sy[1024], n = cpu ? 1024 : 16;
	for (int j = 0; j < n; ++j) {
		sx[j] = (j * 37 + step * (1 + j % 5)) % COLS;
		sy[j] = (j * 19 + j / 7 + step * (1 + j % 3)) % ROWS;
	}
	for (int y = 0; y < ROWS; y++)
		for (int x = 0; x < COLS; x++) {
			int best = COLS + ROWS;
			for (int j = 0; j < n; j++) {
				int d = abs(x - sx[j]) + abs(y - sy[j]);
				if (d < best)
					best = d;
			}
			out[y * COLS + x] = (best + step) % 8;
		}
}

static Frustum camera(unsigned step, unsigned p, bool wide)
{
	unsigned x = 3 * step + 8 * p, y = 2 * step + 4 * p;
	// The projected origin stays camera-relative even when all readers
	// use the conservative union rectangle.
	return (Frustum){.plane = {{1, 0, 0, -(float)x}, {-1, 0, 0, x + (wide ? 79 : 63)},
	                 {0, 1, 0, -(float)y}, {0, -1, 0, y + (wide ? 43 : 35)}, {0, 0, 1, 0}, {0, 0, -1, 1}},
	.draw                   = {1 + 3 * step + COLS * 2 * step}};
}

static void dispatch(vrx_encoder_t e, unsigned id, vrx_compute_handle_t h, unsigned groups)
{
	assert(vrx_plan_dispatch(e, id, (vrx_dispatch_t){h, {groups, 1, 1}}));
}

static Frame frame(const Scene *s, unsigned index)
{
	Frame    f = {.step = index % PERIOD};
	uint32_t heights[CELLS];
	Frustum  planes[CAMERAS];
	uint64_t start = now();
	f.start        = start;
	terrain(s->cpu, f.step, heights);
	// Always prepare the full request, including cameras without a live producer.
	unsigned cameras = VIEWS / s->readers;
	for (unsigned p = 0; p < cameras; p++)
		planes[p] = camera(f.step, p, cameras == 1);
	f.input           = SDL_murmur3_32(planes, cameras * sizeof(*planes), SDL_murmur3_32(heights, sizeof heights, 0));
	uint64_t prepared = now();
	waited            = 0;
	vrx_encoder_t e   = vrx_plan_begin(s->r, s->plan, 0, (vrx_texture_view_t){0});
	assert(e.worker);
	f.slot = s->r->backend.ring.frame_index;
	assert(f.slot == index % VRX_FRAMES_IN_FLIGHT);
	uint64_t begun = now();
	f.wait         = waited;
	assert((f.wait > 0) == (index >= VRX_FRAMES_IN_FLIGHT));
	assert(vrx_graph_vertices(e, VERTICES, &(vrx_vertex_range_t){.buffer = s->vertices, .count = 3 * VIEWS, .stride = 16, .origin = VRX_IMPORTED_INITIALIZED}));
	assert(vrx_graph_indices(e, INDICES, (vrx_buffer_slice_t){s->indices, 0, 6}, VRX_INDEX_U16, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_table(e, ALBEDO, s->materials, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_table(e, TABLE, s->buffers[f.slot][TABLE], VRX_PRODUCED));
	void *data = vrx_graph_alloc(e, HEIGHTS, &(vrx_allocation_t){VRX_ALLOC_STORAGE, CELLS, {0, 4, 4}});
	assert(data);
	memcpy(data, heights, sizeof heights);
	for (unsigned b = SHADOW; b < TABLE; b++)
		if (b != FILTER || s->post)
			assert(vrx_graph_buffer(e, b, slice(s, f.slot, b, 0), VRX_PRODUCED));
	dispatch(e, DEPTH, s->depth, CELLS / 128);
	dispatch(e, SHADE, s->shade, CELLS / 128);
	if (s->post)
		dispatch(e, BLUR, s->blur, CELLS / 128);
	dispatch(e, EXPAND, s->expand, BLOCKS);
	for (unsigned p = 0; p < s->producers; p++) {
		Frustum *view = vrx_graph_alloc(e, version(CAMERA, p), &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, sizeof(Frustum), 16}});
		assert(view);
		*view = planes[p];
		for (unsigned b = MASK; b <= RECORDS; b++)
			assert(vrx_graph_buffer(e, version(b, p), slice(s, f.slot, b, p), VRX_PRODUCED));
		dispatch(e, CLASSIFY + p, s->classify, BLOCKS);
		if (s->hierarchical)
			dispatch(e, SCAN + p, s->scan, 1);
		dispatch(e, SCATTER + p, s->scatter, BLOCKS);
	}
	for (unsigned i = 0; i < s->views; i++) {
		f.images[i] = vrx_plan_output(e, TARGET + i);
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = DRAW + i, .mesh = {VERTICES, INDICES}, .bindings = {.pipeline = s->pipeline, .material = s->paint, .sequence = (unsigned)planes[i / s->readers].draw[0]}, .vertex_range = {3 * i, 3}, .instances = TABLE, .generation = 1, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS, .arguments = version(COMMAND, i / s->readers)}));
	}
	uint64_t recorded = now();
	if (!vrx_renderer_compile(s->r)) {
		fprintf(stderr, "%s %s\n", SDL_GetError(), vrx_logical_error());
		abort();
	}
	uint64_t compiled = now();
	f.commands        = SDL_murmur3_32(s->r->commands.buffer, s->r->commands.head, 0);
	uint64_t hashed   = now();
	if (!vrx_renderer_submit(s->r)) {
		fprintf(stderr, "%s\n", SDL_GetError());
		abort();
	}
	uint64_t end = now();
	f.stats      = vrx_renderer_stats(s->r);
	f.prepare    = prepared - start;
	f.begin      = begun - prepared - f.wait;
	f.record     = recorded - begun;
	f.compile    = compiled - recorded;
	f.hash       = hashed - compiled;
	f.submit     = end - hashed;
	f.wall       = end - start;
	return f;
}

#include "audit.h"

static void report(unsigned i, const Frame *f)
{
	vrx_compile_stats_t c = f->stats.compile;
	printf("frame=%u step=%u slot=%u start=%" PRIu64 " prepare=%" PRIu64 " begin=%" PRIu64 " wait=%" PRIu64 " record=%" PRIu64 " compile=%" PRIu64 " hash=%" PRIu64 " submit=%" PRIu64 " wall=%" PRIu64
	       " peak=%" PRIu64 " t1=%" PRIu64 " t2=%zu draws=%u dispatch=%u live=%u bytes=%" PRIu64 " copies=%u requests=%u input=%u commands=%u retained=%" PRIu64 "\n",
	i, f->step, f->slot, f->start, f->prepare, f->begin, f->wait, f->record, f->compile, f->hash, f->submit, f->wall,
	c.peak_bytes, c.t1_bytes, f->stats.command_bytes, c.emitted_draws, c.dispatches, c.live_groups, c.transferred_bytes, c.emitted_copies, c.uploads.reservations, f->input, f->commands, c.transient.retained);
}

static void audit_frames(const Scene *s, unsigned base)
{
	for (unsigned k = 0; k < PERIOD; k++) {
		Frame frames[VRX_FRAMES_IN_FLIGHT];
		for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
			frames[i] = frame(s, base + k * VRX_FRAMES_IN_FLIGHT + i);
		drain(s);
		for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
			inspect(s, &frames[i]);
	}
}

#include "../admission/profile.h"

int main(int argc, char **argv)
{
	assert(argc >= 7 && argc <= 9);
	unsigned api = atoi(argv[1]), height = atoi(argv[2]), readers = atoi(argv[3]), post = atoi(argv[4]), cost = atoi(argv[5]), audit = atoi(argv[6]);
	assert(api <= 1 && (height == 360 || height == 1440 || height == 2160) && (readers == 2 || readers == 6) && post <= 1 && cost <= 1 && audit <= 1);
	Scene s        = {.width = height * 16 / 9, .height = height, .readers = readers, .producers = VIEWS / readers, .views = VIEWS, .post = post, .cpu = height == 360};
	s.hierarchical = argc >= 8 && atoi(argv[7]);
	uint64_t start = now();
	create_device(&s, api, audit, cost);
	create_buffers(&s);
	if (argc == 9) {
		assert(!s.hierarchical);
		profile(&s, api, cost, audit, atoi(argv[8]));
		close_device(&s, audit);
		return 0;
	}
	s.plan = make_plan(&s);
	drain(&s);
	printf("api=%u height=%u readers=%u post=%u cost=%u audit=%u setup=%" PRIu64 "\n", api, height, readers, post, cost, audit, now() - start);
	if (audit) {
		audit_frames(&s, 0);
	} else {
		Frame frames[WARM + SAMPLES];
		for (unsigned i = 0; i < WARM; i++)
			frames[i] = frame(&s, i);
		uint64_t cpu = ns(CLOCK_PROCESS_CPUTIME_ID);
		start        = now();
		for (unsigned i = WARM; i < WARM + SAMPLES; i++)
			frames[i] = frame(&s, i);
		uint64_t submitted = now();
		drain(&s);
		uint64_t end = now();
		cpu          = ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
		printf("elapsed=%" PRIu64 " cpu=%" PRIu64 " drain=%" PRIu64 " peak_vk=%" PRIu64 " live_vk=%" PRIu64 "\n", end - start, cpu, end - submitted, peak_device_bytes(), retained_device_bytes());
		for (unsigned i = 0; i < WARM + SAMPLES; i++)
			report(i, &frames[i]);
	}
	close_device(&s, audit);
	return 0;
}
