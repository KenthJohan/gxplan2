#include "scene.h"
#include "../../support/rendering/triangle.h"
#include "../support/gpu/vrx_gpu_assets.h"
#include "../support/gpu/direct_draw.h"
#include "graph.h"
static SDL_GPUDevice               *device;
static SDL_Window                  *window;
static SDL_GPUTexture              *target;
static SDL_GPUTransferBuffer       *download;
static SDL_GPUGraphicsPipeline     *pipeline;
static vrx_sdlgpu_pipeline_t        borrowed;
static SDL_GPUTextureSamplerBinding pairs[MATERIALS];
static vrx_sdlgpu_material_t        materials[MATERIALS];

static vrx_renderer_t       *renderer;
static vrx_pipeline_handle_t managed_pipeline;
static vrx_material_handle_t managed_materials[MATERIALS];
static bool                  automatic_end;
static const uint32_t        shader[] =
#include "../flecs/src/scaling_spv.h"
;

static vrx_backend_t backend;

static void init_graphics(bool managed, const SceneInput *s)
{
	REQUIRE(SDL_Init(SDL_INIT_VIDEO));
	window = SDL_CreateWindow("Renderer comparison", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	REQUIRE(window && device && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
#ifdef VRX_DIRECT_VULKAN
	REQUIRE(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM);
#else
	REQUIRE(format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
#endif
	target         = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){.type = SDL_GPU_TEXTURETYPE_2D, .format = format, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1});
	unsigned bytes = PIXELS * 4;
#ifdef VRX_BENCH_RECORDING
	if (s->controls.audit && bytes < 80 * s->count)
		bytes = 80 * s->count;
#endif
	(void)s;
	download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = bytes});
	REQUIRE(target && download);
	if (!managed)
		pipeline = grid_pipeline(device, window, shader, sizeof shader, 1);
	create_materials(device, pairs, materials);
}

static void fini_graphics(void)
{
	if (pipeline)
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

static SDL_GPUBuffer         *buffers[3];
static SDL_GPUTransferBuffer *staging[VRX_FRAMES_IN_FLIGHT];
static unsigned               sizes[3];

static void download_image(uint32_t *pixels)
{
	memcpy(pixels, read_pixels(device, target, download), PIXELS * 4);
	SDL_UnmapGPUTransferBuffer(device, download);
}

static void upload(SDL_GPUCommandBuffer *cmd, SDL_GPUTransferBuffer *src, unsigned first, unsigned end)
{
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	unsigned offset = 0;
	for (unsigned a = first; a < end; a++) {
		SDL_UploadToGPUBuffer(pass, &(SDL_GPUTransferBufferLocation){src, offset},
		&(SDL_GPUBufferRegion){buffers[a], 0, sizes[a]}, false);
		offset += sizes[a];
	}
	SDL_EndGPUCopyPass(pass);
}

static void setup(const SceneInput *s, bool direct, bool managed)
{
	init_graphics(managed, s);
	sizes[0] = s->vertices_B;
	sizes[1] = s->indices_B;
	sizes[2] = 80 * s->count;
	if (managed)
		return;
	SDL_GPUBufferUsageFlags usage[] = {SDL_GPU_BUFFERUSAGE_VERTEX, SDL_GPU_BUFFERUSAGE_INDEX, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ};
	for (unsigned a = 0; a < 3; a++) {
		if (!direct && (!s->resident || a == 2))
			continue;
		buffers[a] = SDL_CreateGPUBuffer(device, &(SDL_GPUBufferCreateInfo){.size = sizes[a], .usage = usage[a]});
		CHECK(buffers[a]);
	}
	if (s->resident) {
		SDL_GPUTransferBuffer *src = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.size = sizes[0] + sizes[1], .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD});
		CHECK(src);
		char *data = SDL_MapGPUTransferBuffer(device, src, false);
		CHECK(data);
		memcpy(data, s->vertices, sizes[0]);
		memcpy(data + sizes[0], s->indices, sizes[1]);
		SDL_UnmapGPUTransferBuffer(device, src);
		SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
		CHECK(cmd);
		upload(cmd, src, 0, 2);
		CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
		SDL_ReleaseGPUTransferBuffer(device, src);
	}
}

static void teardown(void)
{
	for (unsigned a = 0; a < 3; a++)
		if (buffers[a])
			SDL_ReleaseGPUBuffer(device, buffers[a]);
	fini_graphics();
}

static vrx_frame_t        frame;
static vrx_t2cmd_list_t   list;
static vrx_buffer_slice_t geometry[2];
static Draw               bins[MESHES];

#ifdef VRX_BENCH_RECORDING
/* All measured scenes upload one contiguous matrix and record stream.
 * Snapshot it while mapped, then check the actual destination after submit. */
static uint8_t  expected_storage[50000 * 80];
static unsigned storage_offset;

static void capture_storage(const SceneInput *s)
{
	vrx_t2cmd_upload_buffer_t upload;
	size_t                    offset = sizeof(vrx_t2cmd_op_t) + (s->resident ? 0 : 2 * sizeof upload);
	CHECK(list.head >= offset + sizeof upload);
	memcpy(&upload, list.buffer + offset, sizeof upload);
	CHECK(upload.op == VRX_T2OP_UPLOAD_BUFFER && upload.destination.buffer.id == backend.ring.uploads->buffers[VRX_FRAME_STORAGE].id);
	unsigned bytes = upload.destination.byte_size;
	CHECK(bytes == 80 * s->count && bytes <= sizeof expected_storage);
	CHECK(upload.source_offset <= list.staging_size && bytes <= list.staging_size - upload.source_offset);
	memcpy(expected_storage, backend.ring.mapped_base + upload.source_offset, bytes);
	storage_offset = upload.destination.byte_offset;
}

static void check_buffer(void *native, unsigned offset, unsigned size, const void *expected)
{
	if (!device) {
		native_check_buffer(((vkx_buffer_t *)native)->handle, offset, size, expected);
		return;
	}
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	SDL_DownloadFromGPUBuffer(pass, &(SDL_GPUBufferRegion){native, offset, size}, &(SDL_GPUTransferBufferLocation){download, 0});
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const void *bytes = SDL_MapGPUTransferBuffer(device, download, false);
	CHECK(bytes && !memcmp(bytes, expected, size));
	SDL_UnmapGPUTransferBuffer(device, download);
}

unsigned check_buffers(const SceneInput *s)
{
	static bool checked_resident;
	unsigned    bytes = 80 * s->count;
	check_buffer(vrx_registry_frame(backend.resources, VRX_FRAME_STORAGE), storage_offset, bytes, expected_storage);
	if (!checked_resident) {
		for (unsigned j = 0; j < 2; j++) {
			vrx_buffer_slice_t slice = geometry[j];
			if (!s->resident) {
				vrx_t2cmd_upload_buffer_t upload;
				memcpy(&upload, list.buffer + sizeof(vrx_t2cmd_op_t) + j * sizeof upload, sizeof upload);
				CHECK(upload.op == VRX_T2OP_UPLOAD_BUFFER && upload.destination.byte_size == sizes[j]);
				slice = upload.destination;
			}
			void *native = s->resident ? vrx_registry_native(backend.resources, slice.buffer) : vrx_registry_frame(backend.resources, j);
			check_buffer(native, slice.byte_offset, sizes[j], j ? (void *)s->indices : (void *)s->vertices);
			bytes += sizes[j];
		}
		checked_resident = s->resident;
	}
	return bytes;
}
#endif

#ifdef VRX_BENCH_ADDRESSING
static vrx_buffer_handle_t second_indices;
static bool                alternate_widths;

static void setup_indices(const SceneInput *s)
{
	alternate_widths = s->controls.layout == ALTERNATE_WIDTHS;
	if (s->controls.layout == ALTERNATE_HANDLES) {
		vrx_buffer_desc_t desc = {s->indices_B, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL};
		CHECK(vrx_buffer_create(backend.resources, &desc, &second_indices));
		void *dst = vrx_registry_native(backend.resources, second_indices);
		CHECK(backend.state->ops->initialize(backend.state, dst, s->indices, s->indices_B) == VRX_UPLOAD_COMPLETE);
	}
}
#endif

static vrx_execution_plan_t *plan;
static vrx_texture_view_t    color_view;
uint64_t                     plan_ns;

static void setup_vrx(const SceneInput *s, bool managed, bool native)
{
	if (!native)
		setup(s, false, managed);
	else {
		sizes[0] = s->vertices_B;
		sizes[1] = s->indices_B;
		sizes[2] = 80 * s->count;
	}
	unsigned           v        = s->resident ? 256 : (sizes[0] + 255) & ~255u;
	unsigned           i        = s->resident ? 256 : (sizes[1] + 255) & ~255u;
	unsigned           m        = (sizes[2] + (s->controls.indirect ? 20 * s->count : 0) + 255) & ~255u;
	unsigned           workers  = s->pool ? s->controls.workers : 1;
	unsigned           capacity = (s->count + workers - 1) / workers;
	vrx_encoder_desc_t encoders = {workers, capacity, capacity * sizeof(vrx_gcmd_indexed_t)};
	vrx_frame_limits_t limits   = {v + i + m, v, i, m, s->count + 3};
	if (s->controls.recording) {
		/* Size the selection arena for sampled packets and up to 256 imports. */
		encoders.payload_bytes = 256 * capacity + 128 * 1024;
		color_view             = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
		if (!native)
			for (unsigned j = 0; j < MATERIALS; j++)
				materials[j].views = s->samples + j;
		if (s->controls.recording == REUSED_PLAN) {
			uint64_t start = SDL_GetTicksNS();
			plan           = compile_scene(s);
			plan_ns        = SDL_GetTicksNS() - start;
			CHECK(plan);
		} else if (s->controls.audit) {
			/* The plan revision consumes one generation. Reserve that same
			 * identity before comparing the unmodified command digests. */
			CHECK(vrx_texture_identity().id);
		}
	}
	if (managed) {
		renderer = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.device = device, .window = window, .offscreen_target = target, .renderer.limits = limits, .renderer.encoders = encoders});
		CHECK(renderer);
		CHECK(triangle_pipeline(renderer, window, &triangle_shader, shader, sizeof shader, 1, &managed_pipeline));
		for (unsigned j = 0; j < MATERIALS; ++j)
			CHECK(vrx_sdlgpu_material(renderer, materials + j, managed_materials + j));
	} else {
		CHECK(vrx_frame_init(&frame, &encoders));

#ifdef VRX_DIRECT_VULKAN
		if (native) {
			native_setup(s, &backend, limits, geometry);
#ifdef VRX_BENCH_ADDRESSING
			setup_indices(s);
#endif
			return;
		}
#endif
		CHECK(vrx_sdlgpu_init(&backend, device, window, &limits));
		borrowed                    = (vrx_sdlgpu_pipeline_t){pipeline, model_layout};
		*vrx_sdlgpu_views(&backend) = (vrx_sdlgpu_views_t){&borrowed, 1, materials, MATERIALS, target};
	}
	if (s->resident) {
		for (unsigned a = 0; a < 2; a++) {
			vrx_buffer_desc_t desc = {sizes[a], a ? VRX_BUFFER_INDEX : VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
			if (managed)
				CHECK(vrx_renderer_buffer(renderer, &desc, a ? (void *)s->indices : (void *)s->vertices, &geometry[a].buffer));
			else
				CHECK(vrx_sdlgpu_backend_import_buffer(&backend, buffers[a], &desc, &geometry[a].buffer));
			geometry[a].byte_size = sizes[a];
		}
	}
#ifdef VRX_BENCH_ADDRESSING
	setup_indices(s);
#endif
}

static void init_vrx(const SceneInput *s) { setup_vrx(s, false, false); }
static void init_explicit(const SceneInput *s) { setup_vrx(s, true, false); }
static void init_managed(const SceneInput *s)
{
	automatic_end = true;
	setup_vrx(s, true, false);
}

static inline void encode(vrx_encoder_t encoder, vrx_gring_slice_t m, Binding b, unsigned first, unsigned count, bool batch)
{
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {geometry[0].buffer, geometry[0].byte_offset + 60 * b.mesh, 60},
	      .indices               = {geometry[1].buffer, geometry[1].byte_offset + 6 * b.mesh, 6},
	      .vertex_stride         = 20,
	      .index_format          = VRX_INDEX_U16,
	      .count                 = 3},
	.instances      = {m.destination.buffer, m.destination.byte_offset + 64 * first, 64 * count},
	.instance_owner = m.instance_owner,
	.instance_count = count,
	.flags          = batch ? VRX_GCMD_INDEXED_BATCHABLE : 0};
#ifdef VRX_BENCH_ADDRESSING
	bool odd = (b.mesh / TEXTURES) % 2;
	if (second_indices.id && odd)
		draw.geometry.indices.buffer = second_indices;
	if (alternate_widths) {
		draw.geometry.index_format        = odd ? VRX_INDEX_U32 : VRX_INDEX_U16;
		draw.geometry.indices.byte_offset = b.mesh * 12;
		draw.geometry.indices.byte_size   = 3 * draw.geometry.index_format;
	}
#endif
	if (renderer)
		CHECK(vrx_render_indexed(encoder, (vrx_render_draw_t){.pipeline = managed_pipeline, .material = managed_materials[b.material], .sequence = first}, &draw));
	else
		CHECK(vrx_encoder_indexed(encoder, (vrx_draw_t){.sequence = first, .material = b.material}, &draw));
}

typedef struct {
	const SceneInput *scene;
	vrx_gring_slice_t matrices;
} Recording;

static bool record_range(void *arg, unsigned worker)
{
	const Recording  *job      = arg;
	const SceneInput *s        = job->scene;
	unsigned          workers  = s->pool ? s->controls.workers : 1;
	unsigned          stop     = s->count * (worker + 1) / workers;
	vrx_encoder_t     encoder  = renderer ? vrx_renderer_encoder(renderer, worker) : vrx_frame_encoder(&frame, worker);
	unsigned          argument = 0;
	for (unsigned j = s->count * worker / workers; j < stop;) {
		Binding  b   = s->items[j].binding;
		unsigned end = j + 1;
		if (s->resident && s->batch)
			while (end < stop && b.mesh == s->items[end].binding.mesh && b.material == s->items[end].binding.material)
				end++;
		if (s->controls.recording)
			graph_draw(encoder, b, j, end - j, s->batch, s->controls.indirect ? ++argument : 0);
		else
			encode(encoder, job->matrices, b, j, end - j, s->batch);
		j = end;
	}
	return true;
}

static void render_vrx(const SceneInput *s, Observation *o)
{
	uint64_t         start    = SDL_GetTicksNS();
	vrx_phase_desc_t phase    = {scene_order(s)};
	vrx_pass_desc_t  pass     = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}}, .phases = &phase, .phase_count = 1};
	vrx_pass_desc_t  passes[] = {pass, pass};
	passes[1].id              = 1;
	passes[1].color.load      = VRX_LOAD;
	vrx_frame_desc_t desc     = {passes, s->controls.multipass ? 2 : 1};
	if (renderer)
		CHECK(vrx_renderer_begin(renderer, &desc));
	else {
		CHECK(vrx_backend_begin(&backend));
		if (plan)
			CHECK(vrx_frame_begin_plan(&frame, backend.resources, &backend.ring, plan, 0, color_view));
		else if (s->controls.recording == FRESH_GRAPH)
			CHECK(vrx_frame_begin_graph(&frame, backend.resources, &backend.ring, color_view));
		else
			CHECK(vrx_frame_begin(&frame, backend.resources, &backend.ring, &desc));
	}
	uint64_t begun = SDL_GetTicksNS();
	if (!s->resident && !s->controls.recording) {
		vrx_gring_slice_t v, i;
		if (renderer) {
			CHECK(vrx_renderer_alloc(renderer, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, sizes[0], 4}}, &v));
			CHECK(vrx_renderer_alloc(renderer, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, sizes[1], 4}}, &i));
		} else {
			CHECK(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, sizes[0], 4}}, &v));
			CHECK(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, sizes[1], 4}}, &i));
		}
		memcpy(v.cpu_ptr, s->vertices, sizes[0]);
		memcpy(i.cpu_ptr, s->indices, sizes[1]);
		geometry[0] = v.destination;
		geometry[1] = i.destination;
	}
	vrx_gring_slice_t m;
	if (s->controls.recording) {
		m = (vrx_gring_slice_t){.cpu_ptr = bind_scene(s, vrx_frame_encoder(&frame, 0), geometry)};
		CHECK(m.cpu_ptr);
	} else if (renderer)
		CHECK(vrx_renderer_alloc(renderer, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, s->count, model_layout}, &m));
	else
		CHECK(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, s->count, model_layout}, &m));
	unsigned num_bins = 0;
	if (s->binned)
		num_bins = bin_opaque(s, bins, m.cpu_ptr, true);
	else
		for (unsigned j = 0; j < s->count; j++)
			((Matrix *)m.cpu_ptr)[j] = s->items[j].model;
	if (s->controls.indirect) {
		uint64_t before = SDL_GetTicksNS();
		CHECK(!s->pool && !s->binned);
		unsigned                 n = draw_capacity(s);
		vrx_indexed_arguments_t *a = vrx_graph_alloc(vrx_frame_encoder(&frame, 0), SAMPLE_BASE + MATERIALS, &(vrx_allocation_t){VRX_ALLOC_STORAGE, n, {0, 20, 4}});
		CHECK(a);
		for (unsigned j = 0; j < n; j++)
			a[j] = (vrx_indexed_arguments_t){3, j + 1 == n ? s->count - j : 1, 0, 0, 0};
		o->argument_ns = SDL_GetTicksNS() - before;
	}
	uint64_t packed = SDL_GetTicksNS();
	if (s->binned) {
		vrx_encoder_t encoder = renderer ? vrx_renderer_encoder(renderer, 0) : vrx_frame_encoder(&frame, 0);
		for (unsigned j = 0; j < num_bins; j++) {
			Draw d = bins[j];
			if (s->controls.recording)
				graph_draw(encoder, (Binding){d.mesh, d.material}, d.first, d.count, true, 0);
			else
				encode(encoder, m, (Binding){d.mesh, d.material}, d.first, d.count, true);
		}
	} else {
		Recording job = {s, m};
		if (s->pool)
			join_batch(launch(s->pool, s->controls.workers, record_range, &job));
		else
			record_range(&job, 0);
	}
	uint64_t            recorded = SDL_GetTicksNS();
	vrx_compile_stats_t stats;
	if (renderer) {
		if (automatic_end)
			CHECK(vrx_renderer_end(renderer));
		else {
			CHECK(vrx_renderer_compile(renderer));
			CHECK(vrx_renderer_submit(renderer));
		}
#ifdef VRX_PAIRED_END
		automatic_end = !automatic_end;
#endif
		vrx_renderer_stats_t measured = vrx_renderer_stats(renderer);
		stats                         = measured.compile;
		o->t2                         = measured.command_bytes;
	} else {
		vrx_compile_mode_t    mode = s->controls.reference ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED;
		const vrx_executor_t *pool = NULL;
		if (s->pool)
			pool = executor(s->pool);
		CHECK(vrx_frame_compile(&frame, &list, mode, pool));
#ifndef VRX_OWNERSHIP
		o->compile = SDL_GetTicksNS() - recorded;
#endif
#ifdef VRX_DIRECT_VULKAN

		if (s->controls.audit)
			o->digest = SDL_crc32(0, list.buffer, list.head);
#if defined(VRX_BENCH_ADDRESSING) || defined(VRX_BENCH_RECORDING)
		if (s->controls.audit && s->batch)
			check_stream(s, &list);
#endif
#ifdef VRX_BENCH_RECORDING
		if (s->controls.audit && s->batch)
			capture_storage(s);
#endif
#endif
#ifdef VRX_BENCH_ELEMENTS
		o->packets = list.stats.input_draws;
		if (s->controls.audit)
			o->ids = element_audit(s, &list);
#endif
		CHECK(vrx_backend_submit(&backend, &list));
		stats = list.stats;
		if (s->controls.recording)
			CHECK(stats.live_groups == 1 && stats.render_groups == 1 && stats.render_passes == 1 && stats.instances == s->count);
		o->t2 = list.head;
	}
#ifdef VRX_OWNERSHIP
	o->compile = stats.compile_ns;
#endif
	o->submit = SDL_GetTicksNS() - recorded - o->compile;
	o->begin  = begun - start;
	o->pack   = packed - begun;
	o->record = recorded - packed;
#ifdef VRX_BENCH_RECORDING
	o->packets          = stats.input_draws;
	o->requests         = stats.requested_copies;
	o->useful           = stats.useful_bytes;
	o->resolve          = stats.resolve_ns;
	o->gather           = stats.gather_ns;
	o->validate_packets = stats.validate_ns;
	o->partition        = stats.partition_ns;
	o->sort             = stats.sort_ns;
	o->batch            = stats.batch_ns;
	o->allocate         = stats.allocate_ns;
	o->copy             = stats.copy_ns;
#endif
#ifdef VRX_DIRECT_VULKAN
	o->instance = stats.instance_ns;
#endif
	o->emit  = stats.emit_ns;
	o->draws = stats.emitted_draws;
	o->t1    = stats.t1_bytes;
	o->peak  = stats.peak_bytes;
}

static void fini_vrx(void)
{
	vrx_plan_release(plan);
	if (renderer) {
		CHECK(vrx_renderer_destroy(renderer));
	} else {
		if (buffers[0])
			for (unsigned a = 0; a < 2; a++)
				CHECK(vrx_buffer_release(backend.resources, geometry[a].buffer));
		CHECK(vrx_backend_fini(&backend));
		vrx_frame_fini(&frame);
		vrx_t2cmd_list_fini(&list);
	}
	teardown();
}

#ifdef VRX_DIRECT_VULKAN
static void init_native(const SceneInput *s) { setup_vrx(s, false, true); }
static void fini_native(void)
{
	vrx_plan_release(plan);
	native_close();
	CHECK(vrx_backend_fini(&backend));
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
}
const Renderer native_renderer = {init_native, render_vrx, native_read, fini_native};
#endif

static Draw         *draws;
static SDL_GPUFence *fences[VRX_FRAMES_IN_FLIGHT];
static unsigned      slot;

static void init_direct(const SceneInput *s)
{
	setup(s, true, false);
	draws = malloc(s->count * sizeof *draws);
	CHECK(draws);
	unsigned bytes = sizes[2] + (s->resident ? 0 : sizes[0] + sizes[1]);
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++) {
		staging[i] = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.size = bytes, .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD});
		CHECK(staging[i]);
	}
}

static void render_direct(const SceneInput *s, Observation *o)
{
	uint64_t start = SDL_GetTicksNS();
	if (fences[slot]) {
		CHECK(SDL_WaitForGPUFences(device, true, &fences[slot], 1));
		SDL_ReleaseGPUFence(device, fences[slot]);
	}
	char *data = SDL_MapGPUTransferBuffer(device, staging[slot], false);
	CHECK(data);
	uint64_t begun = SDL_GetTicksNS();
	if (!s->resident) {
		memcpy(data, s->vertices, sizes[0]);
		memcpy(data + sizes[0], s->indices, sizes[1]);
		data += sizes[0] + sizes[1];
	}
	for (unsigned j = 0; j < s->count; j++)
		((Matrix *)data)[j] = s->items[j].model;
	o->draws = plan_draws(s, draws, data);
	SDL_UnmapGPUTransferBuffer(device, staging[slot]);
	uint64_t              packed = SDL_GetTicksNS();
	SDL_GPUCommandBuffer *cmd    = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	upload(cmd, staging[slot], s->resident ? 2 : 0, 3);
	SDL_GPUColorTargetInfo color = {.texture = target, .clear_color = {0, 0, 0, 1}, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE};
	SDL_GPURenderPass     *pass  = SDL_BeginGPURenderPass(cmd, &color, 1, NULL);
	CHECK(pass);
	for (unsigned j = 0; j < o->draws; j++) {
		Draw d           = draws[j];
		bool changed     = !j || d.mesh != draws[j - 1].mesh;
		bool first_index = s->controls.addressing & FIRST_INDEX;
		bool base_vertex = s->controls.addressing & BASE_VERTEX;
		bool material    = !j || d.material != draws[j - 1].material;
		direct_draw(cmd, pass, buffers, pipeline, material ? pairs + d.material : NULL, !j, changed && !base_vertex, changed && !first_index,
		base_vertex ? 0 : d.mesh * 60, first_index ? 0 : d.mesh * 6,
		first_index ? 3 * d.mesh : 0, base_vertex ? (int32_t)(3 * d.mesh) : 0, 4 * s->count + d.first, d.count);
	}
	SDL_EndGPURenderPass(pass);
	uint64_t recorded = SDL_GetTicksNS();
	fences[slot]      = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	CHECK(fences[slot]);
	slot      = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	o->submit = SDL_GetTicksNS() - recorded;
	o->begin  = begun - start;
	o->pack   = packed - begun;
	o->record = recorded - packed;
}

static void fini_direct(void)
{
	for (unsigned j = 0; j < VRX_FRAMES_IN_FLIGHT; j++) {
		SDL_ReleaseGPUFence(device, fences[j]);
		SDL_ReleaseGPUTransferBuffer(device, staging[j]);
	}
	free(draws);
	teardown();
}

const Renderer vrx_renderer      = {init_vrx, render_vrx, download_image, fini_vrx};
const Renderer direct_renderer   = {init_direct, render_direct, download_image, fini_direct};
const Renderer explicit_renderer = {init_explicit, render_vrx, download_image, fini_vrx};
const Renderer managed_renderer  = {init_managed, render_vrx, download_image, fini_vrx};
