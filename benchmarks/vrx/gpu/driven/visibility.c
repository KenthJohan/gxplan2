/* One process per strategy. Only the audit reads back images and buffers. */
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include <time.h>

enum {
#if defined(VRX_BENCH_SWEEP)
	SIDE  = 1024,
	N     = 262144,
	ARENA = 34 * 1024 * 1024,
#elif defined(VRX_TEST_LIMIT)
	SIDE  = 512,
	N     = 65536,
	ARENA = 10 * 1024 * 1024,
#else
	SIDE  = 256,
	N     = 10000,
	ARENA = 2 * 1024 * 1024,
#endif
	CAP     = 8192,
	SAMPLES = 101,
	WARM    = 6,
	BYTES   = N * 64,
	IMAGE   = SIDE * SIDE * 4
};
#include "vulkan_images.h"
static test_images_t images;
#include "id_pipeline.h"
#include "readback.h"
#include "visibility.h"
#include "measure.h"
#include "../../src/rendering/backend/sdlgpu/internal.h"
#include <sys/resource.h>

static SDL_GPUDevice         *device;
static SDL_GPUTexture        *target;
static SDL_GPUTransferBuffer *download;
static SDL_Window            *window;
static vrx_renderer_t        *r;
static vrx_render_draw_t      draw;
static vrx_texture_view_t     color, sample, second_sample;
static vrx_buffer_handle_t    vertices, indices;
static bool                   audit;
static unsigned               strategy, scene;
static Candidate              objects[N], cover[2];
static bool                   raw, occlusion;
static unsigned               count = 10000, view_count = 2, population, per_batch, state_change;
static vrx_render_draw_t      second_draw;
static uint64_t               instantiate;
#include "../../src/rendering/compiler/execution.h"
extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *recording, const vrx_snapshot_t *snapshot)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_instantiate(recording, snapshot);
	instantiate    = SDL_GetTicksNS() - start;
	return ok;
}
static unsigned            width, meshes, capacity;
static vrx_indirect_mode_t mode;
static const uint32_t      cover_vertex[] =
#include "occlusion_vert.h"
;
static const uint32_t run_vertex[] =
#include "runs_vert.h"
;
static const uint32_t cover_code[] =
#include "occlusion_spv.h"
;
static uint32_t   ids[2][N];
static Visibility visibility;
static uint64_t   validation, replay;

extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
extern __typeof__(vkx_replay)            __real_vkx_replay;
extern __typeof__(vrx_t2_sdlgpu_replay)  __real_vrx_t2_sdlgpu_replay;

const char *__wrap_vrx_validate_commands(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, vrx_validated_frame_t *frame)
{
	uint64_t    start = SDL_GetTicksNS();
	const char *error = __real_vrx_validate_commands(b, list, frame);
	validation        = SDL_GetTicksNS() - start;
	return error;
}

bool __wrap_vkx_replay(const vrx_backend_t *b, const vrx_validated_frame_t *frame, const vkx_image_t *images_out)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vkx_replay(b, frame, images_out);
	replay         = SDL_GetTicksNS() - start;
	return ok;
}

bool __wrap_vrx_t2_sdlgpu_replay(const vrx_backend_t *b, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *const *targets, const vrx_validated_frame_t *frame)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_vrx_t2_sdlgpu_replay(b, cmd, targets, frame);
	replay         = SDL_GetTicksNS() - start;
	return ok;
}

static uint64_t now_ns(clockid_t clock)
{
	struct timespec t;
	assert(!clock_gettime(clock, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void drain(void)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkQueueWaitIdle(images.queue) == VK_SUCCESS);
}

static void open_scene(bool native)
{
	unsigned            arena   = scene == 16 ? ((128 * count + 65535u) & ~65535u) + 65536u : ARENA;
	unsigned            packets = scene == 16 ? 8 : 2 * N;
	vrx_renderer_desc_t config  = {.limits = {arena + 512, 256, 256, arena, packets + 8}, .encoders = {1, packets, 8 * 1024 * 1024}};
	if (native) {
		r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.renderer = config, .context.target.extent = {SIDE, SIDE}, .debug = audit});
		assert(r);
		test_images_init(&images, *vrx_vulkan_context(r));
	} else {
		assert(SDL_Init(SDL_INIT_VIDEO));
		window = SDL_CreateWindow("VRX tables", SIDE, SIDE, SDL_WINDOW_HIDDEN);
		device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, audit, "vulkan");
		assert(window && device && SDL_ClaimWindowForGPUDevice(device, window));
		target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = SIDE, .height = SIDE, .layer_count_or_depth = 1, .num_levels = 1});
		download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
		red      = solid(device, (SDL_FColor){1, 0, 0, 1});
		blue     = solid(device, (SDL_FColor){0, 0, 1, 1});
		sampler  = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){0});
		assert(target && download && sampler);
		r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.renderer = config, .device = device, .window = window, .offscreen_target = target, .indirect_first_instance = true});
		assert(r);
	}

	bool            packed        = scene >= 3 && !occlusion;
	const uint32_t *vertex        = packed ? run_vertex : occlusion ? cover_vertex :
	                                                                  visibility_vertex;
	size_t          size          = packed ? sizeof run_vertex : occlusion ? sizeof cover_vertex :
	                                                                         sizeof visibility_vertex;
	draw.pipeline                 = make_pipeline(r, native, vertex, size, (vrx_layout_t){1, 64, 64});
	vrx_texture_handle_t colors[] = {vrx_texture_identity(), vrx_texture_identity()};
	draw.material                 = material(r, native, false, colors);
	second_draw                   = draw;
	if (state_change & 1)
		second_draw.material = material(r, native, true, colors);
	if (state_change & 2)
		second_draw.pipeline = make_pipeline(r, native, run_vertex, sizeof run_vertex, (vrx_layout_t){1, 64, 64});
	vrx_material_views_t views;
	assert(vrx_renderer_material_views(r, draw.material, &views));
	sample = views.views[0];
	assert(vrx_renderer_material_views(r, second_draw.material, &views));
	second_sample       = views.views[1];
	color               = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	float    *positions = malloc(24 * meshes);
	uint16_t *elements  = malloc(6 * meshes);
	assert(positions && elements && meshes * 3 <= 65536);
	for (unsigned j = 0; j < meshes; j++) {
		memcpy(positions + 6 * j, (float[]){-1, -1, 2 + (float)j / 100000, -1, -1, 2}, 24);
		for (unsigned k = 0; k < 3; k++)
			elements[3 * j + k] = 3 * j + k;
	}
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24 * meshes, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, positions, &vertices));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){6 * meshes, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, elements, &indices));
	free(positions);
	free(elements);

	candidates(objects, count, SIDE);
	for (unsigned i = 0; i < count; i++) {
		unsigned batch = i / 8, lane = i % 8;
		if (occlusion) {
			objects[i].m[8]  = (i % SIDE) + .5f;
			objects[i].m[9]  = (i / SIDE) + .5f;
			objects[i].m[11] = .5f;
		}
		if (scene == 2 || scene == 5 || scene == 7 || scene >= 14)
			objects[i].m[8] = i;
		if (scene == 16 && per_batch != width) {
			unsigned group = i / width, local = i % width;
			objects[i].m[8] = (local / per_batch) * (count / width) * per_batch + group * per_batch + local % per_batch;
		}
		if (scene == 3 || scene == 6)
			objects[i].m[8] = lane * 1250 + batch;
		if (scene == 4)
			objects[i].m[8] = (batch % 2) * 5000 + (lane / 2) * 1250 + (batch / 2) * 2 + lane % 2;
	}
}

static void close_scene(void)
{
	drain();
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(r));
	if (device) {
		SDL_ReleaseGPUSampler(device, sampler);
		SDL_ReleaseGPUTexture(device, red);
		SDL_ReleaseGPUTexture(device, blue);
		SDL_ReleaseGPUTransferBuffer(device, download);
		SDL_ReleaseGPUTexture(device, target);
		SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
		SDL_DestroyWindow(window);
		SDL_Quit();
	}
}

typedef struct {
	uint64_t            wall, prepare, pack, record, submit, validate, replay, t2, instantiate;
	unsigned            step, requested[2];
	vrx_compile_stats_t stats;
	uint64_t            wait;
	unsigned            slot;
} Frame;

// In each view the foreground moves relative to a distant grid.
// All coordinates are exact binary fractions in the half-height viewport.
static Candidate occluder(unsigned step, unsigned view, Frustum *camera_view)
{
	int pan = ((int)(step % 4) - 1) * (view ? -9 : 9);
	if (scene == 13)
		pan = ((int[]){-12, 96, 260, 0})[(step + view) % 4];
	int w                    = ((int[]){3, 50, 128, 128})[scene - 10];
	int dx                   = pan / 4;
	camera_view->plane[0][3] = dx;
	camera_view->plane[1][3] = SIDE - dx;
	camera_view->plane[3][3] = SIDE / 2;
	Candidate t              = objects[N - 1];
	t.m[6]                   = 1;    // Foreground, projected with the full camera translation.
	t.m[11]                  = 1024; // Conservative even across the cut.
	t.m[0]                   = w / 128.f;
	t.m[1]                   = 42 / 128.f;
	t.m[12]                  = (pan + w) / 128.f - 1;
	t.m[13]                  = 42 / 128.f - .5f;
	return t;
}

static unsigned uncovered(unsigned view)
{
	int      w    = cover[view].m[0] * 128;
	int      left = (cover[view].m[12] + 1) * 128 - w;
	unsigned n    = 0;
	for (unsigned i = 0; i < N - 1; i++) {
		int px = (int)(i % SIDE) + left / 4;
		if (px < -1 || px > SIDE)
			continue;
		int x = px - left, y = i / SIDE;
		// Twice the pixel center, expanded by a pixel in every direction.
		if (x < 1 || y < 1 || (2 * x + 3) * 42 + (2 * y + 3) * w >= 252 * w)
			ids[view][n++] = i;
	}
	ids[view][n++] = N - 1;
	return n;
}

static unsigned batch_end(unsigned view, unsigned first, unsigned kept)
{
	unsigned end = first + 1;
	while (end < kept && ids[view][end] / width == ids[view][first] / width)
		end++;
	return end;
}

// Host reference for packed geometry. Keep absolute indices in one vertex
// slice. The hardware instance ID resets at each command and sequence
// carries the prefix base so application IDs agree with the device runs.
static void host_batches(vrx_encoder_t e, unsigned view, unsigned kept)
{
	unsigned id = view_id(view);
	if (!visibility.host_plan)
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = RENDER_VIEW + view, .observable = !view, .color = {.load = view ? VRX_LOAD : VRX_CLEAR, .input = view ? VIEW_A + TARGET : 0, .output = id + TARGET, .clear = {0, 0, 1, 1}}}));
	vrx_indexed_arguments_t *commands = NULL;
	if (strategy == CPU_INDIRECT && kept) {
		unsigned n = 0;
		for (unsigned i = 0; i < kept; i = batch_end(view, i, kept))
			++n;
		commands = vrx_graph_alloc(e, id + COMMAND, &(vrx_allocation_t){VRX_ALLOC_STORAGE, n, {0, 20, 4}});
		assert(commands);
	}
	for (unsigned i = 0, j = 0; i < kept; j++) {
		unsigned end  = strategy == DIRECT ? i + 1 : batch_end(view, i, kept);
		unsigned mesh = (ids[view][i] / width) % meshes;
		if (commands)
			commands[j] = (vrx_indexed_arguments_t){3, end - i, 0, 0, 0};
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
		                                 .bindings        = {.pipeline = draw.pipeline, .material = draw.material, .sequence = sequence_base(view) + i, .samples = (vrx_version_id_t[]){3, 3}, .sample_count = 2},
		                                 .id              = RENDER_VIEW + view,
		                                 .mesh            = {1, 2},
		                                 .index_range     = {3 * mesh, 3},
		                                 .instances       = id,
		                                 .instance_range  = {i, end - i},
		                                 .flags           = VRX_GCMD_INDEXED_LOGICAL_IDS,
		                                 .arguments       = commands ? id + COMMAND : 0,
		                                 .argument_offset = commands ? 20 * j : 0}));
		i = end;
	}
}

static void inspect(FILE *file, unsigned slot, const Frame *sample_frame, const Frustum views[2], const vrx_version_t *uploads, vrx_buffer_slice_t records)
{
	static vrx_instance_record_t refs[2 * N];
	unsigned                     used = 0;
	static uint8_t               pixels[IMAGE];
	static Candidate             expected[N];
	static bool                  selected[N];
	unsigned                     argument = 4;
	drain();
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download_bytes(&images, pixels, IMAGE);
	for (unsigned i = 0; i < view_count; i++) {
		if (occlusion) {
			objects[0].m[5] = views[i].plane[0][3];
			objects[N - 1]  = cover[i];
		}
		unsigned n;
		if (occlusion && strategy == INSTANCED) {
			for (n = 0; n < N; n++)
				ids[i][n] = n;
		} else
			n = strategy == 7 ? uncovered(i) : visible_ids(objects, count, views + i, ids[i]);
		assert(occlusion || n == sample_frame->requested[i]);
		unsigned kept = n > capacity ? capacity : n;
		if (scene >= 3) {
			unsigned live = 0;
			for (unsigned k = 0; k < kept; k++)
				live += !k || ids[i][k] / width != ids[i][k - 1] / width;
			printf("audit_step=%u view=%u slot=%u visible=%u nonempty=%u\n", sample_frame->step, i, slot, kept, live);
			if (!occlusion)
				for (unsigned k = 0; k < kept; k++) {
					unsigned index = ids[i][k], mesh = (index / width) % meshes;
					unsigned cell = (SIDE / 2 - 1 - index / SIDE + (1 - i) * SIDE / 2) * SIDE + index % SIDE;
					assert(pixels[4 * cell + 2] == (i && visibility.second_material ? 255 : 0));
					assert(pixels[4 * cell + 1] == 1 + ((sequence_base(i) + k + mesh * 13) * 17 + index) % 254);
				}
		}
		unsigned lit = 0;
		for (unsigned j = 0; j < SIDE * SIDE / 2; j++)
			lit += pixels[4 * (j + (1 - i) * SIDE * SIDE / 2)] != 0;
		assert(occlusion ? lit > 0 : lit == kept);
		vrx_buffer_slice_t payload = uploads[2 * i].extent.buffer;
		check_bytes(r, device, download, uploads[2 * i + 1].extent.buffer, views + i);
		if (strategy >= GPU_INDIRECT && strategy != INSTANCED_PLAN) {
			check_bytes(r, device, download, payload, objects);
			if (visibility.mode)
				assert(audit_run(&visibility, r, device, download, slot, i, payload, ids[i], n) == kept);
			else
				audit_visibility(&visibility, r, device, download, slot, i, payload, ids[i], n);
		} else {
			memset(selected, 0, sizeof selected);
			for (unsigned j = 0; j < kept; j++) {
				expected[j]         = objects[ids[i][j]];
				selected[ids[i][j]] = true;
			}
			unsigned tail = kept;
			for (unsigned j = 0; j < N; j++)
				if (!selected[j])
					expected[tail++] = objects[j];
			assert(tail == N);
			check_bytes(r, device, download, payload, expected);
			if (visibility.host_plan)
				for (unsigned first = 0; first < kept;) {
					unsigned end = meshes == 1 ? kept : batch_end(i, first, kept);
					for (unsigned k = first; k < end; k++)
						refs[used++] = (vrx_instance_record_t){payload.byte_offset + 64 * k, sequence_base(i) + first, k - first, 0};
					first = end;
				}
			if (strategy == CPU_INDIRECT && kept) {
				static vrx_indexed_arguments_t args[N];
				unsigned                       count = 0;
				for (unsigned first = 0; first < kept;) {
					unsigned end  = meshes == 1 ? kept : batch_end(i, first, kept);
					args[count++] = (vrx_indexed_arguments_t){3, end - first, 0, 0, 0};
					first         = end;
				}
				vrx_buffer_slice_t bytes = uploads[argument++].extent.buffer;
				assert(bytes.byte_size == count * 20);
				check_bytes(r, device, download, bytes, args);
			}
		}
	}
	if (visibility.host_plan) {
		assert(records.byte_size == used * sizeof(*refs));
		if (used)
			check_bytes(r, device, download, records, refs);
	}
	assert(fwrite(pixels, 1, IMAGE, file) == IMAGE);
}

#include "direct_runs.h"

static Frame frame(unsigned step, FILE *file, bool drained)
{
	static const unsigned populations[][2] = {{CAP, 6000}, {1537, 9900}, {6000, 6000}, {N, 512}, {0, 0}, {512, 0}, {0, 6000}, {0, 0}};
	bool                  gpu              = strategy >= GPU_INDIRECT && strategy != INSTANCED_PLAN;
	Frame                 f                = {.step = step};
	Frustum               views[2];
	unsigned              kept[2];
	uint64_t              start = SDL_GetTicksNS();
	for (unsigned i = 0; i < view_count; i++) {
		unsigned n = populations[step % 4 + (scene == 1 ? 4 : 0)][i];
		if (scene >= 3) {
			if (scene == 16)
				n = population;
			else if (scene >= 14)
				n = ((unsigned[]){N - 1, 0, 32000, N})[(step / 3 + i) % 4];
			else if (scene == 8 || scene == 9)
				n = populations[step % 4][i];
			else
				n = occlusion ? N : 1248;
		}
		unsigned shift = scene >= 3 && scene <= 7 ? (step % 4) * 8 : 0;
		views[i]       = camera(i, i && scene != 2 && (scene < 14 || scene == 16) ? count - n - shift : shift, n);
		if (occlusion)
			cover[i] = occluder(step, i, &views[i]);
		if (mode) {
			views[i].draw[1] = width;
			views[i].draw[2] = meshes;
			views[i].draw[3] = visibility.compact_empty;
		}
		/* Sorted columns have a known contiguous range. GPU runs
		 * receive only the frustum. Never build a host list for them. */
		f.requested[i] = gpu || scene == 2 || occlusion ? n : visible_ids(objects, count, views + i, ids[i]);
		kept[i]        = f.requested[i] > capacity ? capacity : f.requested[i];
	}
	uint64_t prepared = SDL_GetTicksNS();
	if (raw)
		return direct_frame(f, views, start, prepared, file, drained);
	slot_wait = 0;
	assert(visibility.plan ? vrx_renderer_begin_plan(r, visibility.plan, 0, color) : vrx_renderer_begin_graph(r, color));
	vrx_encoder_t e    = vrx_renderer_encoder(r, 0);
	unsigned      slot = r->backend.ring.frame_index;
	f.slot             = slot;
	f.wait             = slot_wait;
	assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = vertices, .count = 3 * meshes, .stride = 8, .origin = VRX_IMPORTED_INITIALIZED}));
	assert(vrx_graph_indices(e, 2, (vrx_buffer_slice_t){indices, 0, 6 * meshes}, VRX_INDEX_U16, VRX_IMPORTED_INITIALIZED));
	assert(vrx_graph_texture(e, 3, sample));
	if (visibility.second_material)
		assert(vrx_graph_texture(e, SECOND_SAMPLE, second_sample));
	if (!visibility.plan)
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, VIEW_B + TARGET));
	uint64_t bound = SDL_GetTicksNS();
	for (unsigned i = 0; i < view_count; i++) {
		if (occlusion) {
			objects[0].m[5] = views[i].plane[0][3];
			objects[N - 1]  = cover[i];
		}
		upload_candidates(e, i, objects, count, views + i, ids[i], gpu || scene == 2 || occlusion ? 0 : kept[i]);
	}
	uint64_t packed = SDL_GetTicksNS();
	for (unsigned i = 0; i < view_count; i++) {
		if (!gpu && meshes > 1)
			host_batches(e, i, kept[i]);
		else
			visibility_draw(e, i ? second_draw : draw, i, gpu ? GPU_INDIRECT : strategy, gpu ? 0 : kept[i], i && visibility.second_material);
		if (gpu)
			visibility_dispatch(&visibility, e, slot, i, false);
	}
	uint64_t recorded = SDL_GetTicksNS();
	instantiate       = 0;
	if (!vrx_renderer_compile(r)) {
		fprintf(stderr, "%s %s\n", SDL_GetError(), vrx_logical_error());
		abort();
	}
	vrx_version_t      uploads[6];
	vrx_buffer_slice_t records = {0};
	if (audit) {
		if (visibility.host_plan)
			records = record_slice(r);
		unsigned requests = r->commands.stats.uploads.reservations;
		assert(requests >= 2 * view_count && requests <= 6);
		for (unsigned j = 0; j < requests; j++)
			assert(vrx_renderer_upload_version(r, j, j + 1, uploads + j));
	}
	uint64_t compiled = SDL_GetTicksNS();
	validation = replay = 0;
	assert(vrx_renderer_submit(r));
	uint64_t end = SDL_GetTicksNS();
	if (drained)
		drain();
	f.wall        = SDL_GetTicksNS() - start;
	f.prepare     = prepared - start;
	f.pack        = packed - bound;
	f.record      = recorded - prepared - f.pack;
	f.submit      = end - compiled;
	f.validate    = validation;
	f.replay      = replay;
	f.instantiate = instantiate;
	f.t2          = r->commands.head;
	f.stats       = vrx_renderer_stats(r).compile;
	if (audit)
		inspect(file, slot, &f, views, uploads, records);
	return f;
}

static void report(Frame f)
{
	vrx_compile_stats_t c = f.stats;
	printf("step=%u a=%u b=%u wall=%" PRIu64 " prepare=%" PRIu64 " pack=%" PRIu64 " record=%" PRIu64 " compile=%" PRIu64 " resolve=%" PRIu64 " emit=%" PRIu64 " instance=%" PRIu64 " submit=%" PRIu64 " validate=%" PRIu64 " replay=%" PRIu64 " peak=%" PRIu64 " t1=%" PRIu64 " t2=%" PRIu64 " draws=%u dispatch=%u bytes=%" PRIu64 " copies=%u tables=%u instantiate=%" PRIu64 " wait=%" PRIu64 " slot=%u\n",
	f.step, f.requested[0], f.requested[1], f.wall, f.prepare, f.pack, f.record, c.compile_ns, c.resolve_ns, c.emit_ns, c.instance_ns, f.submit, f.validate, f.replay, c.peak_bytes, c.t1_bytes, f.t2, c.emitted_draws, c.dispatches, c.transferred_bytes, c.emitted_copies, c.uploads.table_bytes, f.instantiate, f.wait, f.slot);
}

int main(int argc, char **argv)
{
	unsigned samples      = SAMPLES;
	bool     hierarchical = false;
	bool     series       = argc >= 7 && !strcmp(argv[1], "--series");
	if (series) {
		samples      = atoi(argv[2]);
		hierarchical = atoi(argv[3]);
		assert(samples && samples <= 1000);
		argv += 3;
		argc -= 3;
	}
	assert(argc == 4 || argc == 5 || argc == 13 || argc == 14);
	strategy   = atoi(argv[2]);
	scene      = atoi(argv[3]);
	bool sweep = scene == 16;
	assert(sweep == (argc >= 13));
	audit      = argc == (sweep ? 14 : 5);
	FILE *file = audit ? fopen(argv[argc - 1], "wb") : NULL;
	assert(!audit || file);
	uint64_t start    = SDL_GetTicksNS();
	raw               = atoi(argv[1]) == 2;
	occlusion         = scene >= 10 && scene <= 13;
	mode              = strategy == 8 ? VRX_INDIRECT_FIXED : strategy >= 4 && strategy <= 6 ? strategy - 3 :
	                                                                                          0;
	width             = scene == 7 || scene == 9 || scene >= 14 ? 1 : mode || scene == 5 || scene == 8 ? 8 :
	                                                                                                     N;
	meshes            = scene == 7 || scene == 9 ? N : (mode || scene == 5 || scene == 8) && scene != 6 && scene < 14 ? 125 :
	                                                                                                                    1;
	capacity          = scene >= 14 ? N - 1 : scene >= 3 ? N :
	                                                       CAP;
	unsigned commands = mode ? capacity / width : 0;
	if (sweep) {
		count        = atoi(argv[4]);
		population   = atoi(argv[5]);
		commands     = atoi(argv[6]);
		width        = atoi(argv[7]);
		meshes       = atoi(argv[8]);
		view_count   = atoi(argv[9]);
		per_batch    = atoi(argv[10]);
		state_change = atoi(argv[11]);
		hierarchical = atoi(argv[12]);
		capacity     = count;
		assert(count && count <= N && count <= SIDE * SIDE / 2 && population <= count && meshes && meshes <= 21845);
		assert(width && 128 % width == 0 && per_batch && width % per_batch == 0 && (per_batch == width || count % width == 0));
		assert(view_count == 1 || view_count == 2);
		assert(state_change < 4 && (!state_change || view_count == 2));
		assert((mode && commands >= (count + width - 1) / width && commands <= 65535) || (strategy == GPU_INDIRECT && !commands && meshes == 1));
		assert(!raw || (!hierarchical && mode));
	} else {
		count = N;
		assert(strategy != INSTANCED_PLAN || scene < 3 || (scene >= 5 && scene <= 9));
		assert(!hierarchical || (strategy >= GPU_INDIRECT && strategy != INSTANCED_PLAN));
	}
	assert(!raw || (strategy >= 4 && strategy <= 8 && !occlusion && scene != 15));
	assert(sweep || scene < 14 || (N == 65536 && mode && audit));
	open_scene(atoi(argv[1]));
	vrx_capabilities_t caps = vrx_renderer_capabilities(r);
	if (mode && (!caps.indirect_first_instance || (mode != VRX_INDIRECT_INDIVIDUAL && commands > caps.max_indirect_draws) || (mode == VRX_INDIRECT_COUNTED && !caps.indirect_count))) {
		fprintf(stderr, "unsupported run mode %u\n", mode);
		close_scene();
		return 77;
	}
	if (series)
		printf("samples=%u hierarchical=%u\n", samples, hierarchical);
	if (scene >= 3 || strategy == INSTANCED_PLAN || series)
		printf("scene=%u api=%d strategy=%u width=%u meshes=%u limit=%u first=%u count=%u\n", scene, atoi(argv[1]), strategy, width, meshes, caps.max_indirect_draws, caps.indirect_first_instance, caps.indirect_count);
	uint64_t opened  = SDL_GetTicksNS();
	unsigned scratch = 0;
	uint64_t plan_ns = 0;
	visibility       = (Visibility){.views = view_count, .count = count, .capacity = capacity, .reuse = scene == 15, .mode = mode, .commands = commands, .width = width, .meshes = meshes, .compact_empty = strategy == 8 || strategy == 6, .second_material = state_change & 1, .host_plan = strategy == INSTANCED_PLAN, .hierarchical = hierarchical};
	if (strategy >= GPU_INDIRECT) {
		if (!visibility.host_plan)
			visibility_buffers(&visibility, r);
		if (raw)
			direct_setup();
		else {
			uint64_t before_plan = SDL_GetTicksNS();
			visibility.plan      = visibility_plan(&visibility, 0);
			if (!visibility.plan) {
				fprintf(stderr, "plan: %s\n", vrx_logical_error());
				abort();
			}
			plan_ns = SDL_GetTicksNS() - before_plan;
			if (!visibility.host_plan)
				visibility_setup(&visibility, r, strategy == 7 ? cover_code : classify_code, strategy == 7 ? sizeof cover_code : sizeof classify_code);
		}
		if (!visibility.host_plan)
			for (unsigned j = MASK; j <= RECORDS; j++)
				scratch += output_offset(&visibility, view_count - 1, j) + visibility.sizes[j - MASK];
	}
	printf("base=%" PRIu64 " setup=%" PRIu64 " scratch=%u\n", opened - start, SDL_GetTicksNS() - opened, scratch);
	printf("plan_ns=%" PRIu64 " candidates=%u capacity=%u commands=%u\n", plan_ns, count, capacity, visibility.commands);
	if (sweep)
		printf("views=%u per_batch=%u state=%u hierarchical=%u visible=%u\n", view_count, per_batch, state_change, hierarchical, population);
	for (unsigned i = 0; i < (audit ? 12 : WARM); i++)
		report(frame(i, file, false));
	if (audit)
		assert(!fclose(file));
	else {
		for (unsigned pass = 0; pass < 2; pass++) {
			Frame frames[1000];
			drain();
			uint64_t window = now_ns(CLOCK_MONOTONIC);
			uint64_t begin = SDL_GetTicksNS(), process = now_ns(CLOCK_PROCESS_CPUTIME_ID);
			for (unsigned i = 0; i < samples; i++)
				frames[i] = frame(i, NULL, pass);
			uint64_t submitted = SDL_GetTicksNS();
			drain();
			uint64_t elapsed = SDL_GetTicksNS() - begin;
			process          = now_ns(CLOCK_PROCESS_CPUTIME_ID) - process;
			printf("window_start=%" PRIu64 " window_end=%" PRIu64 "\n", window, now_ns(CLOCK_MONOTONIC));
			printf("drained=%u elapsed=%" PRIu64 " cpu=%" PRIu64 " drain=%" PRIu64 "\n", pass, elapsed, process, begin + elapsed - submitted);
			for (unsigned i = 0; i < samples; i++)
				report(frames[i]);
		}
#ifdef VRX_BENCH_RUNS
		extern uint64_t retained_device_bytes(void);
		printf("retained=%" PRIu64 " frozen=%zu stream=%zu\n", retained_device_bytes(), raw ? 0 : vrx_frozen_draw_capacity_bytes(r->backend.ring.uploads), r->commands.capacity);
#endif
		struct rusage usage;
		assert(!getrusage(RUSAGE_SELF, &usage));
		printf("rss=%ld peak_vk=%" PRIu64 "\n", usage.ru_maxrss * 1024, peak_device_bytes());
	}
	if (raw)
		direct_close();
	if (strategy >= GPU_INDIRECT)
		visibility_release(&visibility, r);
	close_scene();
}
