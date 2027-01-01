/* Vary declaration count at constant physical work. Split a single
 * resident copy into disjoint pieces. Work IDs restore contiguous order
 * even when the two encoders record the pieces in a different order. */
#include "device.h"
#include "plan_inputs.h"
#include "recording/declarations.h"
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

enum { SOURCE = 1,
	DEST,
	MESH,
	COLOR,
	MAX_COPIES = 2048,
	FRAMES     = 101,
	WARM       = 16 };
static const float         points[] = {-.125f, -.125f, .125f, -.125f, 0, .125f};
static uint32_t            words[BYTES / 4];
static vrx_buffer_handle_t source;
static vrx_texture_view_t  view;

typedef struct {
	const char *name;
	bool        render, culled;
	unsigned    draws;
} scene_t;

static unsigned piece(unsigned k, unsigned n)
{
	return (k * 73 + 11) % n;
}

static vrx_execution_plan_t *definition(scene_t s, unsigned n)
{
	vrx_work_t    work[MAX_COPIES + 1];
	vrx_access_t  uses[MAX_COPIES][2];
	vrx_version_t v[] = {plan_buffer(SOURCE, SOURCE, BYTES, VRX_IMPORTED_INITIALIZED), plan_buffer(DEST, DEST, BYTES, VRX_PRODUCED),
	plan_buffer(MESH, MESH, 24, VRX_IMPORTED_INITIALIZED), plan_image(COLOR, COLOR, VRX_PRODUCED)};
	for (unsigned k = 0; k < n; ++k) {
		unsigned i       = piece(k, n);
		uses[k][0]       = plan_device(SOURCE, true, VRX_READ);
		uses[k][1]       = plan_device(DEST, true, VRX_WRITE);
		uses[k][0].range = uses[k][1].range = plan_range(i * (BYTES / n), BYTES / n);
		work[k]                             = (vrx_work_t){.id = i + 1, .kind = VRX_WORK_COPY, .accesses = uses[k], .access_count = 2};
	}
	const vrx_access_t       read    = plan_read(MESH, VRX_ACCESS_VERTEX);
	const vrx_plan_buffer_t  rule    = {MESH, {0, 8, 4}, 0};
	const vrx_attachment_t   color   = plan_color(0, COLOR);
	const vrx_render_group_t render  = {.attachments = &color, .attachment_count = 1};
	work[n]                          = (vrx_work_t){.id = n + 1, .render = &render, .accesses = &read, .access_count = 1, .observable = !s.culled};
	const vrx_logical_phase_t phase  = {1, VRX_PHASE_STRICT, &work[n].id, 1};
	const vrx_logical_pass_t  pass   = {1, &phase, 1};
	const vrx_root_t          output = {VRX_ROOT_EXPORT, DEST};
	const vrx_root_set_t      roots  = {&output, n && !s.culled};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = n ? v : v + 2, .version_count = (n ? 2 : 0) + 2 * s.render, .buffers = &rule, .buffer_count = s.render, .work = work, .work_count = n + s.render, .passes = &pass, .pass_count = s.render, .choices = &roots, .choice_count = 1});
}

static void frame(scene_t s, unsigned n, vrx_execution_plan_t *plan)
{
	vrx_texture_view_t target_view = s.render ? view : (vrx_texture_view_t){0};
	assert(plan ? vrx_renderer_begin_plan(r, plan, 0, target_view) : vrx_renderer_begin_graph(r, target_view));
	vrx_encoder_t e    = vrx_renderer_encoder(r, 0);
	vrx_encoder_t peer = vrx_renderer_encoder(r, 1);
	assert(peer.worker);
	if (s.render) {
		for (unsigned k = 0; k < s.draws; ++k)
			assert(vrx_graph_draw_array(k & 1 ? peer : e, &(vrx_graph_array_t){.id = n + 1, .bindings = {.pipeline = array, .material = materials[0], .sequence = s.draws - k}, .vertices = MESH, .model = {1}}));
		if (!plan)
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = n + 1, .color = {.output = COLOR, .clear = {0, 0, 1, 1}}, .observable = !s.culled}));
		assert(vrx_graph_vertices(peer, MESH, &(vrx_vertex_range_t){.buffer = vertices, .count = 3, .stride = 8, .origin = VRX_IMPORTED_INITIALIZED}));
	}
	if (n) {
		if (!plan) {
			for (unsigned k = 0; k < n; ++k) {
				unsigned    i     = piece(k, n);
				vrx_bytes_t range = {i * (BYTES / n), BYTES / n};
				assert(vrx_graph_copy(k & 1 ? peer : e, &(vrx_graph_copy_t){.id = i + 1, .source = SOURCE, .destination = DEST, .read = range, .write = range}));
			}
			if (!s.culled)
				assert(vrx_graph_root(e, VRX_ROOT_EXPORT, DEST));
		}
		assert(vrx_graph_buffer(e, DEST, (vrx_buffer_slice_t){generated, 0, BYTES}, VRX_PRODUCED));
		assert(vrx_graph_buffer(peer, SOURCE, (vrx_buffer_slice_t){source, 0, BYTES}, VRX_IMPORTED_INITIALIZED));
	}
	if (!vrx_renderer_end(r)) {
		fprintf(stderr, "%s %u: %s %s\n", s.name, n, vrx_logical_error(), SDL_GetError());
		abort();
	}
}

static void drain(void)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(images.context.gpu.device) == VK_SUCCESS);
}

static uint64_t ticks(clockid_t clock)
{
	struct timespec t;
	assert(!clock_gettime(clock, &t));
	return UINT64_C(1000000000) * t.tv_sec + t.tv_nsec;
}

/* Warm, repeated reads of the actual joined slots. Volatile loads keep
 * each pass distinct. No probe runs during the frame windows. */
static uint64_t walk(const vrx_joined_t *j, unsigned count, unsigned repeats)
{
	uint64_t total = 0;
	for (unsigned k = 0; k < repeats; ++k) {
		for (unsigned i = 0; i < count; ++i) {
			bool render = j->desc.work[i].kind == VRX_WORK_RENDER;
#ifdef VRX_8D2
			const volatile vrx_render_input_t *list = j->renders + i;
			const volatile vrx_device_input_t *op   = j->devices + i;
			total += render ? list->group.draw_count : op->copy.destination.byte_size;
#else
			const volatile vrx_work_input_t *op = j->payloads + i;
			total += render ? op->render.group.draw_count : op->copy.destination.byte_size;
#endif
		}
	}
	return total;
}

static uint32_t verify(scene_t s, unsigned n, const vrx_renderer_stats_t *stats)
{
	const vrx_compile_stats_t *a      = &stats->compile;
	unsigned                   groups = n + s.render;
	assert(a->declared_groups == groups && a->live_groups == (s.culled ? 0 : groups));
	assert(a->input_draws == s.draws && a->emitted_draws == (s.culled ? 0 : s.draws));
	assert(a->requested_copies == (s.culled ? 0 : n));
	assert(a->emitted_copies == (n && !s.culled) && a->transferred_bytes == a->emitted_copies * BYTES);
	assert(stats->outcome == (a->live_groups ? VRX_FRAME_SUBMITTED : VRX_FRAME_EMPTY));
	assert(!!stats->command_bytes == !!a->live_groups);
	if (n && !s.culled)
		check_bytes(r, device, download, (vrx_buffer_slice_t){generated, 0, BYTES}, words);
	if (s.render && !s.culled) {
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
		assert(green == (s.draws ? 32u : 0u));
		return SDL_crc32(0, pixels, BYTES);
	}
	return 0;
}

static void measure(scene_t s, unsigned n, bool reuse, unsigned step)
{
	vrx_execution_plan_t *plan = reuse ? definition(s, n) : NULL;
	assert(!reuse || plan);
	frame(s, n, plan);
	drain();
	vrx_renderer_stats_t   first  = vrx_renderer_stats(r);
	uint32_t               image  = verify(s, n, &first);
	uint32_t               stream = first.command_bytes ? SDL_crc32(0, r->commands.buffer, first.command_bytes) : 0;
	const vrx_recording_t *f      = r->frame.recording;
	const vrx_joined_t    *j      = f->joined;
	/* These scenes have no dispatches or transients. The last occupied
	 * column is operand scratch, a copy's access pair or the empty roots. */
	const void *end = j->desc.roots;
	if (reuse)
		end = j->operands + (n ? 2 : s.render);
	else if (n)
		end = j->desc.work[n + s.render - 1].accesses + 2;
	size_t occupied = (const unsigned char *)end - (const unsigned char *)j;
	assert(occupied <= f->graph_capacity);
	const unsigned       groups = n + s.render, repeats = 65536 / (groups ? groups : 1);
	uint64_t             walks[FRAMES], latency[FRAMES];
	vrx_renderer_stats_t samples[FRAMES];
	for (unsigned i = 0; i < FRAMES; ++i) {
		uint64_t start = ticks(CLOCK_THREAD_CPUTIME_ID);
		uint64_t sum   = walk(j, groups, repeats);
		walks[i]       = ticks(CLOCK_THREAD_CPUTIME_ID) - start;
		assert(sum == (uint64_t)repeats * ((n ? BYTES : 0) + s.draws));
	}
	for (unsigned i = 0; i < WARM; ++i)
		frame(s, n, plan);
	drain();
	uint64_t cpu = ticks(CLOCK_PROCESS_CPUTIME_ID), start = SDL_GetTicksNS();
	for (unsigned i = 0; i < FRAMES; ++i) {
		frame(s, n, plan);
		samples[i] = vrx_renderer_stats(r);
	}
	drain();
	uint64_t elapsed = SDL_GetTicksNS() - start;
	cpu              = ticks(CLOCK_PROCESS_CPUTIME_ID) - cpu;
	for (unsigned i = 0; i < FRAMES; ++i) {
		start = SDL_GetTicksNS();
		frame(s, n, plan);
		if (first.compile.live_groups)
			drain();
		latency[i] = SDL_GetTicksNS() - start;
	}
	vrx_renderer_stats_t last = vrx_renderer_stats(r);
	assert(verify(s, n, &last) == image);
	assert(last.command_bytes == first.command_bytes && (!last.command_bytes || SDL_crc32(0, r->commands.buffer, last.command_bytes) == stream));
	for (unsigned i = 0; i < FRAMES; ++i) {
		const vrx_compile_stats_t *a = &samples[i].compile;
		assert(a->peak_bytes == first.compile.peak_bytes && samples[i].command_bytes == first.command_bytes);
		assert(a->live_groups == first.compile.live_groups && a->emitted_draws == first.compile.emitted_draws && a->transferred_bytes == first.compile.transferred_bytes);
		printf("%s,%u,%s,%u,%u,%u,%u,%u,%u,%" PRIu64 ",%zu,%zu,%zu,%" PRIu64 ",%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%08x,%08x\n",
		s.name, step, reuse ? "plan" : "fresh", i, groups, a->live_groups, s.draws, a->emitted_draws, a->emitted_copies, a->transferred_bytes, samples[i].command_bytes,
		occupied, f->graph_capacity, a->peak_bytes, repeats, walks[i], a->resolve_ns, a->partition_ns, a->compile_ns, elapsed, cpu, latency[i], image, stream);
	}
	vrx_plan_release(plan);
}

int main(int argc, char **argv)
{
	assert(argc == 3 && (!strcmp(argv[1], "sdl") || !strcmp(argv[1], "vulkan")));
	bool reuse = !strcmp(argv[2], "plan");
	assert(reuse || !strcmp(argv[2], "fresh"));
	vrx_renderer_desc_t desc = {.limits = {1 << 20, 1 << 18, 1 << 18, 1 << 18, 256}, .encoders = {2, 32, 1 << 20}};
	open_configured_device(!strcmp(argv[1], "vulkan"), points, desc, false);
	view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	for (unsigned i = 0; i < SDL_arraysize(words); ++i)
		words[i] = i * 31 + 1;
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){BYTES, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, words, &source));
	puts("scene,step,path,frame,groups,live,inputs,draws,copies,transfer_B,t2_B,joined_B,capacity_B,peak_B,walks,walk_ns,resolve_ns,partition_ns,compile_ns,elapsed_ns,process_ns,latency_ns,image_crc,t2_crc");
	const scene_t  scenes[] = {{"device", false, false, 0}, {"clear", true, false, 0}, {"mixed", true, false, 32}, {"culled", true, true, 32}};
	const unsigned counts[] = {0, 1, 32, 256, 1};
	for (unsigned i = 0; i < SDL_arraysize(scenes); ++i)
		for (unsigned k = 0; k < SDL_arraysize(counts); ++k)
			measure(scenes[i], counts[k], reuse, k);
	if (reuse)
		measure(scenes[0], MAX_COPIES, true, SDL_arraysize(counts));
	close_device();
}
