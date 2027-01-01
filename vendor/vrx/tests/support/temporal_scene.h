#pragma once
#include "temporal.h"
#include "plan_inputs.h"
#include "readback.h"
#include "../../src/rendering/resources/transient.h"
#include <stdio.h>

/* Two producer definitions, each with a pair of legal terminal sets.
 * Read the same minimap in both views. The unconditional copy records a
 * visible frame marker independently of either view's color roots. */
enum { SCENE = 1,
	MAP,
	MARKER,
	PAINT,
	MAIN_COLOR,
	SECOND_COLOR,
	FILTERED,
	MAP_INPUT };
enum { STAMP = 1,
	REFRESH,
	MAIN_VIEW,
	OVERLAY,
	SECOND_VIEW };
enum { MAP_TRIANGLES = 512,
	MAP_BYTES        = MAP_TRIANGLES * 24 };
typedef struct {
	vrx_renderer_t       *renderer;
	vrx_element_table_t  *revision;
	vrx_element_handle_t  layers[2];
	uint64_t              frame;
	vrx_execution_plan_t *plan[2];
	vrx_buffer_handle_t   maps[MAP_VERSIONS], markers[VRX_FRAMES_IN_FLIGHT];
	vrx_pipeline_handle_t pipe;
	vrx_material_handle_t paint;
	vrx_texture_view_t    texture;
} temporal_scene_t;

typedef struct {
	vrx_output_t        image[2];
	vrx_buffer_handle_t marker;
	float               points[6];
	unsigned            side;
} view_result_t;

static vrx_execution_plan_t *view_plan(bool refresh)
{
	vrx_version_t            v[]           = {plan_buffer(SCENE, SCENE, 24, VRX_IMPORTED_INITIALIZED),
	                     plan_buffer(MAP, MAP, MAP_BYTES, refresh ? VRX_PRODUCED : VRX_IMPORTED_INITIALIZED),
	                     plan_buffer(MARKER, MARKER, 24, VRX_PRODUCED), plan_image(PAINT, PAINT, VRX_IMPORTED_INITIALIZED),
	                     plan_image(MAIN_COLOR, MAIN_COLOR, VRX_PRODUCED), plan_image(SECOND_COLOR, SECOND_COLOR, VRX_PRODUCED),
	                     plan_image(FILTERED, MAIN_COLOR, VRX_PRODUCED), plan_buffer(MAP_INPUT, MAP_INPUT, MAP_BYTES, VRX_IMPORTED_INITIALIZED)};
	const vrx_plan_buffer_t  rules[]       = {{SCENE, {0, 8, 4}, 0}, {MAP, {0, 8, 4}, 0}, {MAP_INPUT, {0, 8, 4}, 0}};
	const vrx_transient_t    colors[]      = {{.slot = MAIN_COLOR, .width = SIDE, .height = SIDE}, {.slot = SECOND_COLOR, .width = SIDE, .height = SIDE}};
	const vrx_attachment_t   attachments[] = {plan_color(0, MAIN_COLOR), plan_color(MAIN_COLOR, FILTERED), plan_color(0, SECOND_COLOR)};
	const vrx_render_group_t render[]      = {{.attachments = attachments, .attachment_count = 1}, {.attachments = attachments + 1, .attachment_count = 1}, {.attachments = attachments + 2, .attachment_count = 1}};
	const vrx_access_t       inputs[]      = {plan_read(SCENE, VRX_ACCESS_VERTEX), plan_read(PAINT, VRX_ACCESS_SAMPLED), plan_read(MAP, VRX_ACCESS_VERTEX)};
	const vrx_access_t       stamp[]       = {plan_device(SCENE, true, VRX_READ), plan_device(MARKER, true, VRX_WRITE)};
	const vrx_access_t       write[]       = {plan_device(MAP_INPUT, true, VRX_READ), plan_device(MAP, true, VRX_WRITE)};
	const vrx_work_t         work[]        = {
    {.id = MAIN_VIEW, .render = render, .accesses = inputs, .access_count = 3},
    {.id = OVERLAY, .render = render + 1, .accesses = inputs, .access_count = 2},
    {.id = SECOND_VIEW, .render = render + 2, .accesses = inputs, .access_count = 3},
    {.id = STAMP, .kind = VRX_WORK_COPY, .observable = true, .accesses = stamp, .access_count = 2},
    {.id = REFRESH, .kind = VRX_WORK_COPY, .accesses = write, .access_count = 2}};
	const vrx_logical_phase_t phase   = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){MAIN_VIEW, OVERLAY, SECOND_VIEW}, 3};
	const vrx_logical_pass_t  pass    = {1, &phase, 1};
	const vrx_root_t          roots[] = {{VRX_ROOT_READBACK, MAIN_COLOR}, {VRX_ROOT_READBACK, SECOND_COLOR}, {VRX_ROOT_READBACK, FILTERED}};
	const vrx_root_set_t      sets[]  = {{roots, 2}, {roots + 1, 2}};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 7u + refresh, .buffers = rules, .buffer_count = 2u + refresh, .work = work, .work_count = 4u + refresh, .passes = &pass, .pass_count = 1, .choices = sets, .choice_count = 2, .transients = colors, .transient_count = 2});
}

static temporal_scene_t open_views(vrx_renderer_t *r, bool native, vrx_material_handle_t paint)
{
	static const uint32_t code[] =
#include "minimap_spv.h"
	;
	vrx_material_views_t pair;
	assert(vrx_renderer_material_views(r, paint, &pair));
	temporal_scene_t scene = {.renderer = r, .paint = paint, .texture = pair.views[0], .plan = {view_plan(false), view_plan(true)}, .pipe = make_pipeline(r, native, code, sizeof code, (vrx_layout_t){0})};
	assert(scene.plan[0] && scene.plan[1]);
	for (unsigned i = 0; i < MAP_VERSIONS; i++)
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){MAP_BYTES, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, NULL, scene.maps + i));
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, NULL, scene.markers + i));
	scene.revision = vrx_elements_create(2);
	for (unsigned i = 0; i < 2; i++) {
		scene.layers[i] = vrx_element_insert(scene.revision, i, (vrx_element_desc_t){1, paint.id, scene.pipe.id, {0}});
		assert(scene.layers[i].generation);
	}
	assert(vrx_elements_publish(scene.revision));
	return scene;
}

static void close_views(temporal_scene_t *scene)
{
	for (unsigned i = 0; i < MAP_VERSIONS; i++)
		assert(vrx_renderer_release_buffer(scene->renderer, scene->maps[i]));
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
		assert(vrx_renderer_release_buffer(scene->renderer, scene->markers[i]));
	assert(vrx_renderer_release_pipeline(scene->renderer, scene->pipe));
	vrx_elements_release(scene->revision);
	vrx_plan_release(scene->plan[0]);
	vrx_plan_release(scene->plan[1]);
}

/* Always repack the complete selected revision, including changes skipped
 * by an older reader. The two halves advance on alternate source frames. */
static void advance_layers(temporal_scene_t *scene)
{
	uint64_t             frame = ++scene->frame;
	vrx_element_table_t *edit  = vrx_elements_edit(scene->revision);
	vrx_element_desc_t   d     = {1 + (frame + 1) / 2, scene->paint.id, scene->pipe.id, {0}};
	assert(edit && vrx_element_update(edit, scene->layers[frame % 2], d) && vrx_elements_publish(edit));
	vrx_elements_release(scene->revision);
	scene->revision = edit;
}

static void rebuild_map(float *out, const temporal_scene_t *scene, uint64_t source, uint64_t epoch)
{
	unsigned ticks[2];
	for (unsigned i = 0; i < 2; i++) {
		if (scene) {
			assert(scene->frame == source);
			ticks[i] = vrx_element_get(scene->revision, scene->layers[i])->geometry - 1;
		} else
			ticks[i] = (source + i) / 2;
	}
	for (unsigned i = 0; i < MAP_TRIANGLES; i++) {
		unsigned tick = ticks[i & 1];
		float    x    = (((i % 32) + tick + epoch) % 32) * .015625f - .25f;
		float    y    = ((i / 32 + tick * (1 + i % 3)) % 16) * .03125f - .25f;
		float    size = ((i + tick + epoch) % 5 == 0) ? .0625f : .015625f;
		memcpy(out + 6 * i, (float[]){x, y, x + size, y, x, y + size}, 24);
	}
}

/* Reference mode regenerates the selected map as an entry upload, independently
 * of the cached allocation, scheduled copy or prior frame bindings. */
static view_result_t record_views(temporal_scene_t *scene, selection_t s, bool reference, unsigned side, unsigned draws, unsigned effects)
{
	bool            write = s.refresh && !reference;
	vrx_renderer_t *r     = scene->renderer;
	assert(vrx_renderer_begin_plan(r, scene->plan[write], s.effect, (vrx_texture_view_t){0}));
	vrx_encoder_t e      = vrx_renderer_encoder(r, 0);
	float         x      = ((int)(s.frame % 7) - 3) * .03125f;
	view_result_t result = {.side = side, .marker = scene->markers[r->backend.ring.frame_index], .points = {x - .17f, -.15f, x + .17f, -.15f, x, .18f}};
	float        *v      = vrx_graph_alloc(e, SCENE, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
	assert(v);
	memcpy(v, result.points, 24);
	assert(vrx_graph_buffer(e, MARKER, (vrx_buffer_slice_t){result.marker, 0, 24}, VRX_PRODUCED));
	assert(vrx_graph_texture(e, PAINT, scene->texture));
	if (!reference)
		assert(vrx_graph_vertices(e, MAP, &(vrx_vertex_range_t){.buffer = scene->maps[s.buffer], .count = 3 * MAP_TRIANGLES, .stride = 8, .origin = write ? VRX_PRODUCED : VRX_IMPORTED_INITIALIZED}));
	if (reference || write) {
		float *map = vrx_graph_alloc(e, write ? MAP_INPUT : MAP, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3 * MAP_TRIANGLES, {0, 8, 4}});
		assert(map);
		rebuild_map(map, reference ? NULL : scene, s.source, s.epoch);
	}
	for (unsigned k = 0; k < 2; k++) {
		unsigned view = reference ? k : 1 - k;
		unsigned slot = view ? SECOND_COLOR : MAIN_COLOR;
		if (side != SIDE)
			assert(vrx_plan_resize(e, slot, side, side));
		result.image[view] = vrx_plan_output(e, slot);
		unsigned n         = draws + 1 + (view || !s.effect ? 0 : effects);
		for (unsigned i = 0; i < n; i++) {
			unsigned j       = reference ? i : n - 1 - i;
			bool     overlay = j > draws, map = j == draws;
			unsigned group     = view ? SECOND_VIEW : MAIN_VIEW;
			float    intensity = map ? .5f : 1.f - (j % 3) * .125f;
			float    dx        = map ? (view ? .55f : -.55f) : ((int)(j % 5) - 2) * .12f;
			float    dy        = map ? .55f : 0;
			if (overlay) {
				group     = OVERLAY;
				intensity = .25f;
				dy        = -.35f;
			}
			vrx_graph_array_t draw = {.id = group, .vertices = map ? MAP : SCENE, .instance_count = 1, .bindings = {.sequence = view * 10000 + j, .pipeline = scene->pipe, .material = scene->paint, .samples = (vrx_version_id_t[]){PAINT, PAINT}, .sample_count = 2}, .model = {[0] = intensity, [12] = dx, [13] = dy}};
			assert(vrx_graph_draw_array(e, &draw));
		}
	}
	return result;
}

static void read_views(SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, view_result_t out, uint8_t pixels[2][BYTES])
{
	for (unsigned i = 0; i < 2; i++) {
		if (device)
			download_square(device, vrx_sdlgpu_output(out.image[i]).image, download, pixels[i], out.side);
		else {
			test_images_t t         = images;
			t.context.target.image  = vrx_vulkan_output(out.image[i]).image;
			t.context.target.extent = (VkExtent2D){out.side, out.side};
			test_download_bytes(&t, pixels[i], 4 * out.side * out.side);
		}
	}
}
