#include "submission.h"
#include <string.h>

static int                          device_token, window_token, tokens[300];
static SDL_GPUDevice               *device = (SDL_GPUDevice *)&device_token;
static SDL_Window                  *window = (SDL_Window *)&window_token;
static unsigned                     devices, claims, created, released;
static bool                         fail_claim, freed[300];
static SDL_GPUTextureSamplerBinding sampled;

SDL_GPUDevice *SDLCALL SDL_CreateGPUDevice(SDL_GPUShaderFormat formats, bool debug, const char *name)
{
	assert(formats == SDL_GPU_SHADERFORMAT_SPIRV && !debug && !name);
	++devices;
	return device;
}

bool SDLCALL SDL_ClaimWindowForGPUDevice(SDL_GPUDevice *d, SDL_Window *w)
{
	assert(d == device && w == window && devices == 1);
	if (fail_claim)
		return false;
	++claims;
	return true;
}

void SDLCALL SDL_ReleaseWindowFromGPUDevice(SDL_GPUDevice *d, SDL_Window *w)
{
	assert(d == device && w == window && claims == 1 && gpu.created == gpu.released && !gpu.transfers && created == released);
	--claims;
}

void SDLCALL SDL_DestroyGPUDevice(SDL_GPUDevice *d)
{
	assert(d == device && devices == 1 && !claims);
	--devices;
}

SDL_GPUGraphicsPipeline *SDLCALL SDL_CreateGPUGraphicsPipeline(SDL_GPUDevice *d, const SDL_GPUGraphicsPipelineCreateInfo *info)
{
	assert(d == device && info && created < SDL_arraysize(tokens));
	return (SDL_GPUGraphicsPipeline *)&tokens[created++];
}

void SDLCALL SDL_ReleaseGPUGraphicsPipeline(SDL_GPUDevice *d, SDL_GPUGraphicsPipeline *p)
{
	unsigned i = (int *)p - tokens;
	assert(d == device && i < created && !freed[i]);
	freed[i] = true;
	++released;
}

void SDLCALL SDL_BindGPUFragmentSamplers(SDL_GPURenderPass *pass, Uint32 first, const SDL_GPUTextureSamplerBinding *pairs, Uint32 count)
{
	assert(pass && !first && count == 1);
	sampled = *pairs;
}

static vrx_render_draw_t register_draw(vrx_renderer_t *r, unsigned token, vrx_layout_t layout)
{
	vrx_render_draw_t draw = {0};
	assert(!vrx_sdlgpu_pipeline(r, &(SDL_GPUGraphicsPipelineCreateInfo){0}, (vrx_layout_t){0, 64, 64}, &draw.pipeline));
	assert(vrx_sdlgpu_pipeline(r, &(SDL_GPUGraphicsPipelineCreateInfo){0}, layout, &draw.pipeline));
	SDL_GPUTextureSamplerBinding pair = {(SDL_GPUTexture *)&tokens[token], (SDL_GPUSampler *)&tokens[token + 1]};
	vrx_texture_view_t           view = {vrx_texture_identity(), 1, 2, 2, 3, VRX_ASPECT_COLOR};
	assert(vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){&pair, 1, &view}, &draw.material));
	vrx_material_views_t copy;
	assert(vrx_renderer_material_views(r, draw.material, &copy) && copy.count == 1 && copy.views != &view);
	assert(copy.views->texture.id == view.texture.id && copy.views->first_mip == 1 && copy.views->layer_count == 3);
	return draw;
}

static void test_lifetime(void)
{
	vrx_renderer_t *r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window});
	assert(r && claims && vrx_sdlgpu_device(r) == device);
	vrx_capabilities_t caps = vrx_renderer_capabilities(r);
	assert(caps.presentation && caps.offscreen && caps.max_instances_per_draw == UINT32_MAX);
	vrx_render_draw_t            draw = register_draw(r, 1, (vrx_layout_t){0});
	vrx_material_handle_t        plain;
	SDL_GPUTextureSamplerBinding borrowed = {(SDL_GPUTexture *)&tokens[1], (SDL_GPUSampler *)&tokens[2]};
	vrx_texture_view_t           invalid  = {.texture = vrx_texture_identity(), .layer_count = 1, .aspects = VRX_ASPECT_COLOR};
	assert(!vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){&borrowed, 1, &invalid}, &plain));
	assert(vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){&borrowed, 1, NULL}, &plain));
	assert(!vrx_renderer_material_views(r, plain, &(vrx_material_views_t){0}));
	assert(vrx_renderer_release_material(r, plain));
	vrx_gcmd_array_t  cmd    = {.geometry = {.vertices.byte_size = 12, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	vrx_buffer_desc_t desc   = {12, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
	SDL_GPUBuffer    *import = (SDL_GPUBuffer *)&tokens[10];
	assert(vrx_sdlgpu_import_buffer(r, import, &desc, &cmd.geometry.vertices.buffer));
	assert(!vrx_renderer_begin(r, NULL) && !gpu.mapped);
	assert(vrx_renderer_begin(r, &test_desc) && !vrx_renderer_begin(r, &test_desc));
	vrx_encoder_t first = vrx_renderer_encoder(r, 0);
	assert(!vrx_encoder_array(first, (vrx_draw_t){0}, &cmd));
	assert(vrx_render_array(first, draw, &cmd));
	assert(vrx_renderer_end(r) && bound == import && draws == 1 && !uploads);
	assert(vrx_renderer_stats(r).compile.input_draws == 1);
	assert(vrx_renderer_begin(r, &test_desc));
	assert(!vrx_render_array(first, draw, &cmd));
	vrx_encoder_t second = vrx_renderer_encoder(r, 0);
	assert(vrx_render_array(second, draw, &cmd));
	assert(vrx_renderer_release_pipeline(r, draw.pipeline));
	assert(!vrx_render_array(second, draw, &cmd));
	assert(!vrx_renderer_release_pipeline(r, draw.pipeline));
	assert(vrx_renderer_release_material(r, draw.material));
	assert(!vrx_renderer_release_material(r, draw.material));
	assert(!vrx_renderer_material_views(r, draw.material, &(vrx_material_views_t){0}));
	assert(vrx_renderer_compile(r) && vrx_renderer_compile(r));
	assert(vrx_renderer_submit(r) && !released && draws == 2);
	assert(bound_pipeline == (SDL_GPUGraphicsPipeline *)tokens);
	assert(sampled.texture == (SDL_GPUTexture *)&tokens[1] && sampled.sampler == (SDL_GPUSampler *)&tokens[2]);
	vrx_render_draw_t replacement = register_draw(r, 3, (vrx_layout_t){0});
	assert(replacement.pipeline.id != draw.pipeline.id && replacement.material.id != draw.material.id);
	assert(vrx_renderer_begin(r, &test_desc));
	vrx_encoder_t fresh = vrx_renderer_encoder(r, 0);
	assert(!vrx_render_array(fresh, draw, &cmd));
	draw.pipeline = replacement.pipeline;
	assert(!vrx_render_array(fresh, draw, &cmd));
	assert(vrx_render_array(fresh, replacement, &cmd));
	assert(vrx_renderer_release_buffer(r, cmd.geometry.vertices.buffer));
	assert(vrx_renderer_end(r) && !released);
	assert(bound_pipeline == (SDL_GPUGraphicsPipeline *)&tokens[1] && sampled.texture == (SDL_GPUTexture *)&tokens[3]);
	assert(vrx_renderer_begin(r, &test_desc) && !released);
	assert(vrx_renderer_end(r));
	assert(vrx_renderer_begin(r, &test_desc) && released == 1 && freed[0]);
	gpu.fail_wait = true;
	assert(!vrx_renderer_destroy(r) && !gpu.mapped && claims && !freed[1]);
	gpu.fail_wait = false;
	assert(vrx_renderer_destroy(r) && !claims && !devices && freed[1]);
}

static void test_initialization(void)
{
	fail_claim = true;
	assert(!vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window}) && !devices);
	fail_claim = false;
	assert(!vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .renderer.limits.storage_bytes = 1}) && !devices && !claims);
	vrx_sdlgpu_desc_t desc = {.device = device, .window = window, .renderer.limits = test_limits(256), .renderer.encoders = {1, 1, 128}, .renderer.mode = VRX_COMPILE_REFERENCE};
	vrx_renderer_t   *r    = vrx_sdlgpu_create(&desc);
	assert(r && !devices && !claims);
	vrx_buffer_desc_t   ib      = {6, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL};
	unsigned char       data[6] = {1, 2, 3, 4, 5, 6};
	vrx_buffer_handle_t h       = {0};
	outcome                     = ACQUIRE_FAILED;
	assert(!vrx_renderer_buffer(r, &ib, data, &h) && !h.id && gpu.transfers == 3);
	outcome        = PRESENT;
	unsigned waits = gpu.waits;
	assert(vrx_renderer_buffer(r, &ib, data, &h) && gpu.waits == waits + 1 && gpu.transfers == 3);
	assert(!memcmp(upload_word, data, 6) && !upload_word[6] && !upload_word[7]);
	assert(vrx_renderer_release_buffer(r, h));
	gpu.fail_wait = true;
	assert(!vrx_renderer_buffer(r, &ib, data, &h) && gpu.transfers == 4);
	assert(!vrx_renderer_begin(r, &test_desc));
	gpu.fail_idle = true;
	assert(!vrx_renderer_destroy(r) && gpu.transfers == 4);
	gpu.fail_idle = gpu.fail_wait = false;
	assert(vrx_renderer_destroy(r) && !gpu.transfers);
}

static void test_recovery(void)
{
	vrx_renderer_t *r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .renderer.limits = test_limits(256), .renderer.encoders = {1, 1, 128}});
	assert(r);
	vrx_render_draw_t draw = register_draw(r, 4, (vrx_layout_t){0});
	vrx_buffer_desc_t desc = {12, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
	vrx_gcmd_array_t  cmd  = {.geometry = {.vertices.byte_size = 12, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	assert(vrx_renderer_buffer(r, &desc, NULL, &cmd.geometry.vertices.buffer));
	assert(vrx_renderer_begin(r, &test_desc));
	vrx_encoder_t     e = vrx_renderer_encoder(r, 0);
	vrx_gring_slice_t slice;
	assert(!vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 5, {1, 64, 64}}, &slice) && strstr(SDL_GetError(), "storage"));
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}}, &slice));
	assert(vrx_renderer_cancel(r) && !vrx_render_array(e, draw, &cmd));
	assert(!vrx_renderer_cancel(r));
	assert(vrx_renderer_begin(r, &test_desc));
	e                  = vrx_renderer_encoder(r, 0);
	cmd.geometry.count = 4;
	assert(vrx_render_array(e, draw, &cmd));
	assert(!vrx_renderer_end(r) && !gpu.mapped);
	cmd.geometry.count = 3;
	for (unsigned i = PRESENT; i <= SUBMIT_FAILED; ++i) {
		outcome = i;
		assert(vrx_renderer_begin(r, &test_desc));
		e = vrx_renderer_encoder(r, 0);
		assert(vrx_render_array(e, draw, &cmd));
		assert(!vrx_render_array(e, draw, &cmd) && strstr(vrx_encoder_error(), "draw budget"));
		assert(vrx_renderer_compile(r) && !vrx_render_array(e, draw, &cmd));
		assert(vrx_renderer_submit(r) == (i == PRESENT || i == SKIP));
	}
	assert(!vrx_renderer_begin(r, &test_desc));
	gpu.fail_idle = true;
	assert(!vrx_renderer_destroy(r) && claims);
	gpu.fail_idle = false;
	assert(vrx_renderer_destroy(r) && !devices && !claims);
}

static bool dispatch(void *user, uint32_t count, vrx_compile_job_t job, void *context)
{
	unsigned *calls = user;
	++*calls;
	while (count)
		if (!job(context, --count))
			return false;
	return true;
}

static void test_reference_executor(void)
{
	enum { N = 16384 };
	unsigned        calls = 0;
	vrx_executor_t  pool  = {2, &calls, dispatch};
	vrx_renderer_t *r     = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .device = device, .renderer.mode = VRX_COMPILE_REFERENCE, .renderer.executor = &pool, .renderer.encoders = {2, N / 2, N / 2 * sizeof(vrx_gcmd_indexed_t)}, .renderer.limits.max_uploads = N + 1});
	assert(r);
	outcome                 = PRESENT;
	vrx_render_draw_t  draw = register_draw(r, 2, (vrx_layout_t){1, 64, 64});
	vrx_gcmd_indexed_t cmd  = {.geometry = {.vertices.byte_size = 12, .indices.byte_size = 6, .vertex_stride = 4, .index_format = VRX_INDEX_U16, .count = 3}, .instance_count = 1, .flags = VRX_GCMD_INDEXED_BATCHABLE};
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){12, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, NULL, &cmd.geometry.vertices.buffer));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){6, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, NULL, &cmd.geometry.indices.buffer));
	assert(vrx_renderer_begin(r, &test_desc));
	vrx_gring_slice_t slice;
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &slice));
	memset(slice.cpu_ptr, 0, 64);
	cmd.instances      = slice.destination;
	cmd.instance_owner = slice.instance_owner;
	for (unsigned i = 0; i < N; ++i) {
		draw.sequence = i;
		assert(vrx_render_indexed(vrx_renderer_encoder(r, i % 2), draw, &cmd));
	}
	assert(vrx_renderer_end(r) && calls >= 2);
	vrx_renderer_stats_t stats = vrx_renderer_stats(r);
	assert(stats.compile.emitted_draws == N && stats.compile.emitted_copies == N + 1 && stats.command_bytes && stats.cpu_frame_ns);
	assert(vrx_renderer_destroy(r));
}

static void test_budget_diagnostics(void)
{
	vrx_renderer_t *r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .renderer.encoders.payload_bytes = 1});
	assert(r);
	vrx_render_draw_t     draw = register_draw(r, 1, (vrx_layout_t){0});
	vrx_material_handle_t next;
	for (unsigned i = 1; i < 256; ++i)
		assert(vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){0}, &next));
	assert(!vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){0}, &next) && strstr(SDL_GetError(), "256 slots"));
	assert(vrx_renderer_begin(r, &test_desc));
	assert(!vrx_render_array(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_array_t){0}));
	assert(strstr(vrx_encoder_error(), "payload budget"));
	assert(vrx_renderer_destroy(r));
}

/* Releasing a registration after recording must retain its complete
 * identity for validation. Only the surviving commands need a fence. */
static void graph_pins(void)
{
	for (unsigned live = 0; live <= 2; ++live) {
		vrx_renderer_t *r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window});
		assert(r);
		vrx_render_draw_t old = register_draw(r, 10, (vrx_layout_t){0});
		assert(vrx_renderer_release_material(r, old.material) && vrx_renderer_release_pipeline(r, old.pipeline));
		unsigned          first = created;
		vrx_render_draw_t draw  = register_draw(r, 10, (vrx_layout_t){0});
		draw.work               = 1;
		vrx_material_views_t sampled;
		assert(vrx_renderer_material_views(r, draw.material, &sampled));
		vrx_texture_view_t view   = *sampled.views;
		vrx_geometry_t     mesh   = {.vertices.byte_size = 12, .vertex_stride = 4, .count = 3};
		unsigned           buffer = gpu.created;
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){12, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, NULL, &mesh.vertices.buffer));
		vrx_texture_view_t target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
		vrx_version_t      v[]    = {
        {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = mesh.vertices}},
        {.id = 2, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = view}},
        {.id = 3, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = target}},
        {.id = 4, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = target}}};
		vrx_logical_draw_t  d        = {.geometry = mesh, .vertices = 1, .material = {&view, 1}, .samples = &(vrx_version_id_t){2}, .instance_count = 1, .handles = {draw.pipeline, draw.material}};
		vrx_attachment_t    colors[] = {{.view = target, .output = 3}, {.view = target, .output = 4}};
		vrx_work_t          work[]   = {{.id = 1, .render = &(vrx_render_group_t){colors, 1, &d, 1}},
		           {.id = 2, .render = &(vrx_render_group_t){colors + 1, 1, NULL, 0}}};
		vrx_logical_phase_t phase    = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){1, 2}, 2};
		vrx_logical_desc_t  desc     = {.versions = v, .version_count = 4, .work = work, .work_count = 2, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = 1, .roots = &(vrx_root_t){VRX_ROOT_PRESENT, live == 2 ? 3 : 4}, .root_count = !!live};
		/* The next registrations reused both compact slots. Reject each
		 * obsolete generation even when all other declarations match. */
		for (unsigned stale = 0; stale < 2; ++stale) {
			d.handles.pipeline = stale ? draw.pipeline : old.pipeline;
			d.handles.material = stale ? old.material : draw.material;
			assert(vrx_renderer_begin_graph(r, &desc));
			assert(vrx_render_array(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_array_t){.geometry = mesh, .instance_count = 1}));
			assert(!vrx_renderer_compile(r) && strstr(vrx_logical_error(), "differs from declaration"));
			assert(vrx_renderer_cancel(r));
		}
		d.handles.pipeline = draw.pipeline;
		d.handles.material = draw.material;
		assert(vrx_renderer_begin_graph(r, &desc));
		assert(vrx_render_array(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_array_t){.geometry = mesh, .instance_count = 1}));
		assert(vrx_renderer_release_material(r, draw.material) && vrx_renderer_release_pipeline(r, draw.pipeline));
		assert(vrx_renderer_release_buffer(r, mesh.vertices.buffer));
		assert(vrx_renderer_compile(r) && vrx_renderer_compile(r));
		assert(!freed[first] && !gpu.buffers[buffer].released);
		/* Even a failed command acquisition must be irrelevant to a culled graph. */
		outcome         = live ? PRESENT : ACQUIRE_FAILED;
		unsigned before = draws;
		assert(vrx_renderer_submit(r) && !gpu.mapped);
		assert(draws == before + (live == 2) && !!vrx_renderer_stats(r).command_bytes == !!live);
		assert(freed[first] == (live != 2) && gpu.buffers[buffer].released == (live != 2));
		assert(vrx_renderer_destroy(r) && freed[first] && gpu.buffers[buffer].released);
	}
}

int main(void)
{
	test_lifetime();
	test_initialization();
	test_recovery();
	test_reference_executor();
	test_budget_diagnostics();
	graph_pins();
	assert(!gpu.mapped && !gpu.transfers && gpu.created == gpu.released && created == released);
}
