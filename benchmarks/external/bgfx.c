#include "scene.h"
#include <bgfx/c99/bgfx.h>
#include "bgfx_vertex.h"
#include "bgfx_fragment.h"

static bgfx_frame_buffer_handle_t          target;
static bgfx_texture_handle_t               download, textures[MATERIALS];
static bgfx_program_handle_t               program;
static bgfx_uniform_handle_t               sampler, base;
static bgfx_dynamic_vertex_buffer_handle_t storage, vertices;
static bgfx_dynamic_index_buffer_handle_t  indices;
static Draw                               *draws;

static void geometry(const SceneInput *s)
{
	bgfx_update_dynamic_vertex_buffer(vertices, 0, bgfx_make_ref(s->vertices, s->vertices_B));
	bgfx_update_dynamic_index_buffer(indices, 0, bgfx_make_ref(s->indices, s->indices_B));
}

static void init(const SceneInput *s)
{
	if (!s->controls.threaded)
		bgfx_render_frame(0);
	bgfx_init_t config;
	bgfx_init_ctor(&config);
	config.type            = BGFX_RENDERER_TYPE_VULKAN;
	config.fallback        = false;
	config.debug           = false;
	config.profile         = false;
	config.swapChain.width = config.swapChain.height = 0;
	config.swapChain.maxFrameLatency                 = VRX_FRAMES_IN_FLIGHT;
	REQUIRE(bgfx_init(&config));
	REQUIRE(bgfx_get_renderer_type() == BGFX_RENDERER_TYPE_VULKAN);
	unsigned required = s->resident && s->kind == REPEATED ? 1 : s->resident && s->kind == MIXED ? s->count / 5 + 1 :
	                                                                                               s->count;
	if (required >= bgfx_get_caps()->limits.maxDrawCalls) {
		fprintf(stderr, "unsupported draws=%u limit=%u\n", required, bgfx_get_caps()->limits.maxDrawCalls);
		bgfx_shutdown();
		exit(77);
	}
	target   = bgfx_create_frame_buffer(WIDTH, HEIGHT, BGFX_TEXTURE_FORMAT_RGBA8, BGFX_TEXTURE_RT);
	download = bgfx_create_texture_2d(WIDTH, HEIGHT, false, 1, BGFX_TEXTURE_FORMAT_RGBA8, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK, NULL, 0);
	bgfx_set_view_frame_buffer(0, target);
	bgfx_set_view_rect(0, 0, 0, WIDTH, HEIGHT, 0, 1);
	bgfx_set_view_mode(0, BGFX_VIEW_MODE_SEQUENTIAL);
	bgfx_set_view_clear(0, BGFX_CLEAR_COLOR, 0x000000ff, 1, 0);
	bgfx_shader_handle_t vs = bgfx_create_shader(bgfx_make_ref(vertex, sizeof vertex));
	bgfx_shader_handle_t fs = bgfx_create_shader(bgfx_make_ref(fragment, sizeof fragment));
	program                 = bgfx_create_program(vs, fs, true);
	sampler                 = bgfx_create_uniform("material", BGFX_UNIFORM_TYPE_SAMPLER, 1);
	base                    = bgfx_create_uniform("u_base", BGFX_UNIFORM_TYPE_VEC4, 1);
	for (unsigned j = 0; j < MATERIALS; j++) {
		uint32_t pixel = 0xff000000u | (j << 8);
		textures[j]    = bgfx_create_texture_2d(1, 1, false, 1, BGFX_TEXTURE_FORMAT_RGBA8, 0, bgfx_copy(&pixel, 4), 0);
		REQUIRE(textures[j].idx != UINT16_MAX);
	}
	bgfx_vertex_layout_t layout;
	bgfx_vertex_layout_begin(&layout, config.type);
	bgfx_vertex_layout_add(&layout, BGFX_ATTRIB_POSITION, 2, BGFX_ATTRIB_TYPE_FLOAT, false, false);
	bgfx_vertex_layout_add(&layout, BGFX_ATTRIB_COLOR0, 3, BGFX_ATTRIB_TYPE_FLOAT, false, false);
	bgfx_vertex_layout_end(&layout);
	REQUIRE(layout.stride == 20);
	vertices = bgfx_create_dynamic_vertex_buffer(s->vertices_B / 20, &layout, 0);
	indices  = bgfx_create_dynamic_index_buffer(s->indices_B / 2, 0);
	bgfx_vertex_layout_begin(&layout, config.type);
	bgfx_vertex_layout_add(&layout, BGFX_ATTRIB_POSITION, 4, BGFX_ATTRIB_TYPE_FLOAT, false, false);
	bgfx_vertex_layout_end(&layout);
	storage = bgfx_create_dynamic_vertex_buffer(s->count * 5, &layout, BGFX_BUFFER_COMPUTE_READ);
	REQUIRE(vertices.idx != UINT16_MAX && indices.idx != UINT16_MAX && storage.idx != UINT16_MAX);
	REQUIRE(program.idx != UINT16_MAX && target.idx != UINT16_MAX && download.idx != UINT16_MAX);
	draws = malloc(s->count * sizeof *draws);
	REQUIRE(draws);
	if (s->resident)
		geometry(s);
	bgfx_frame(0);
}

void bgfx_flush(void)
{
	/* A frame handoff waits for the previous render submission. */
	bgfx_frame(BGFX_FRAME_FLUSH);
}

typedef struct {
	const SceneInput *scene;
	unsigned          count;
} WorkBatch;

static bool encode_range(void *arg, unsigned worker)
{
	const WorkBatch  *batch   = arg;
	const SceneInput *s       = batch->scene;
	unsigned          workers = s->pool ? s->controls.workers : 1;
	unsigned          start = batch->count * worker / workers, end = batch->count * (worker + 1) / workers;
	bgfx_encoder_t   *enc = bgfx_encoder_begin(s->pool != NULL);
	REQUIRE(enc);
	for (unsigned i = 0; i < 2; i++)
		bgfx_encoder_set_compute_dynamic_vertex_buffer(enc, i, storage, BGFX_ACCESS_READ, 0, UINT32_MAX);
	for (unsigned j = start; j < end; j++) {
		Draw d = draws[j];
		if (j == start || d.mesh != draws[j - 1].mesh) {
			bgfx_encoder_set_dynamic_vertex_buffer(enc, 0, vertices, 3 * d.mesh, 3);
			bgfx_encoder_set_dynamic_index_buffer(enc, indices, 3 * d.mesh, 3);
		}
		if (j == start || d.material != draws[j - 1].material)
			bgfx_encoder_set_texture(enc, 2, sampler, textures[d.material], BGFX_SAMPLER_POINT);
		bgfx_encoder_set_uniform(enc, base, (float[]){4 * s->count + d.first, 0, 0, 0}, 1);
		bgfx_encoder_set_instance_count(enc, d.count);
		bgfx_encoder_set_state(enc, BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A, 0);
		bgfx_encoder_submit(enc, 0, program, 0, j + 1 == end ? BGFX_DISCARD_ALL : BGFX_DISCARD_STATE);
	}
	bgfx_encoder_end(enc);
	return true;
}

static void render_scene(const SceneInput *s, Observation *o)
{
	uint64_t start = SDL_GetTicksNS();
	if (!s->resident)
		geometry(s);
	const bgfx_memory_t *mem = bgfx_alloc(s->count * 80);
	REQUIRE(mem);
	for (unsigned j = 0; j < s->count; j++)
		((Matrix *)mem->data)[j] = s->items[j].model;
	o->draws = plan_draws(s, draws, mem->data);
	bgfx_update_dynamic_vertex_buffer(storage, 0, mem);
	uint64_t  packed = SDL_GetTicksNS();
	WorkBatch batch  = {s, o->draws};
	if (s->pool)
		join_batch(launch(s->pool, s->controls.workers, encode_range, &batch));
	else
		encode_range(&batch, 0);
	uint64_t recorded = SDL_GetTicksNS();
	bgfx_frame(0);
	o->submit = SDL_GetTicksNS() - recorded;
	if (s->controls.threaded) {
		const bgfx_stats_t *stats = bgfx_get_stats();
		if (stats->cpuTimerFreq)
			o->wait = stats->waitRender * 1000000000ull / stats->cpuTimerFreq;
	}
	o->pack   = packed - start;
	o->record = recorded - packed;
}

static void read_image(uint32_t *pixels)
{
	bgfx_texture_region_t src = {.handle = bgfx_get_texture(target, 0)}, dst = {.handle = download};
	bgfx_blit(1, &dst, &src);
	bgfx_frame(0);
	uint32_t ready = bgfx_read_texture(&dst, pixels);
	while (bgfx_frame(0) < ready) {
	}
}

static void fini(void)
{
	bgfx_destroy_dynamic_vertex_buffer(vertices);
	bgfx_destroy_dynamic_vertex_buffer(storage);
	bgfx_destroy_dynamic_index_buffer(indices);
	bgfx_destroy_program(program);
	bgfx_destroy_uniform(base);
	bgfx_destroy_uniform(sampler);
	for (unsigned j = 0; j < MATERIALS; j++)
		bgfx_destroy_texture(textures[j]);
	bgfx_destroy_texture(download);
	bgfx_destroy_frame_buffer(target);
	bgfx_shutdown();
	free(draws);
}

const Renderer bgfx_renderer = {init, render_scene, read_image, fini};
