#include "Vrx.h"
#include "Scenes.h"
#include "Spatials.h"
#include "Shapes.h"
#include "Surfaces.h"
#include "Rendering.h"
#include "Sdl.h"
#include "../../../support/rendering/rectangle.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
	vrx_renderer_t       *renderer;
	vrx_geometry_t        rectangle;
	vrx_material_handle_t material;

	vrx_encoder_t encoder;
	bool          recording;
} VrxRenderer;

typedef struct {
	vrx_target_handle_t handle;
	uint32_t            pass;
	int                 width, height;
} VrxTarget;

typedef struct {
	ecs_entity_t          shape;
	rectangle_fragment_t  fragment;
	vrx_pipeline_handle_t pipeline;
} VrxTechnique;

static ECS_COMPONENT_DECLARE(VrxRenderer);
static ECS_COMPONENT_DECLARE(VrxTarget);
static ECS_COMPONENT_DECLARE(VrxTechnique);
ECS_TAG_DECLARE(VrxFailed);

ecs_entity_t QuadRectangle;
ecs_entity_t SdfRectangle;
ecs_entity_t SdfCircle;

static ecs_entity_t define_technique(ecs_world_t *world, const char *name, ecs_entity_t shape, rectangle_fragment_t fragment)
{
	ecs_entity_t technique = ecs_entity(world, {.name = name});
	ecs_set(world, technique, VrxTechnique, {.shape = shape, .fragment = fragment});
	return technique;
}

static void stop_renderer(ecs_iter_t *it)
{
	ecs_singleton_add(it->stage, VrxFailed);
	ecs_quit(it->world);
	it->interrupted_by = it->system;
}

static void ValidateProfile(ecs_iter_t *it)
{
	const ecs_world_t *world    = it->world;
	ecs_entity_t       profile  = ecs_pair_second(world, it->event_id);
	const ecs_entity_t shapes[] = {ecs_id(Rectangle), ecs_id(Circle)};
	for (size_t i = 0; i < sizeof(shapes) / sizeof(shapes[0]); i++) {
		const DrawWith *mapping = ecs_get_pair(world, profile, DrawWith, shapes[i]);
		if (!mapping) {
			fprintf(stderr, "Profile '%s' lacks a DrawWith mapping for %s\n", ecs_get_name(world, profile), ecs_get_name(world, shapes[i]));
			stop_renderer(it);
			return;
		}
		const VrxTechnique *technique = ecs_is_valid(world, mapping->technique) ? ecs_get(world, mapping->technique, VrxTechnique) : NULL;
		if (!technique || technique->shape != shapes[i]) {
			fprintf(stderr, "Profile '%s' has an incompatible technique for %s\n", ecs_get_name(world, profile), ecs_get_name(world, shapes[i]));
			stop_renderer(it);
			return;
		}
	}
}

static void fail(ecs_iter_t *it, const char *reason)
{
	fprintf(stderr, "Flecs VRX failed: %s\n", reason);
	stop_renderer(it);
}

static void destroy_renderer(VrxRenderer *state)
{
	if (!vrx_renderer_destroy(state->renderer)) {
		// A failed fence wait retains the renderer. Drain before retrying.
		if (!SDL_WaitForGPUIdle(vrx_sdlgpu_device(state->renderer)) ||
		    !vrx_renderer_destroy(state->renderer)) {
			fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
			exit(EXIT_FAILURE);
		}
	}
	state->renderer = NULL;
}

static ECS_DTOR(VrxRenderer, state, {
	destroy_renderer(state);
})

static bool register_window(ecs_world_t *world, VrxRenderer *state, SDL_Window *window, vrx_target_handle_t *out)
{
	if (state->renderer)
		return vrx_sdlgpu_register_window(state->renderer, window, out);

	state->renderer = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window});
	if (!state->renderer)
		return false;
	*out = vrx_renderer_default_target(state->renderer);
	if (!rectangle_mesh(state->renderer, &state->rectangle) ||
	    !vrx_sdlgpu_material(state->renderer, &(vrx_sdlgpu_material_t){0}, &state->material))
		return false;

	// All windows share the first target's format and renderer-owned pipelines.
	ecs_iter_t it = ecs_each(world, VrxTechnique);
	while (ecs_each_next(&it)) {
		VrxTechnique *techniques = ecs_field(&it, VrxTechnique, 0);
		for (int i = 0; i < it.count; i++) {
			if (!rectangle_pipeline(state->renderer, window, techniques[i].fragment, &techniques[i].pipeline)) {
				ecs_iter_fini(&it);
				return false;
			}
		}
	}
	return true;
}

static void CreateTargets(ecs_iter_t *it)
{
	const SdlWindow *windows = ecs_field(it, SdlWindow, 0);
	VrxRenderer     *state   = ecs_field(it, VrxRenderer, 2);
	for (int i = 0; i < it->count; i++) {
		VrxTarget target = {0};
		bool      ok     = register_window(it->stage, state, windows[i].handle, &target.handle);
		// The initial claim also needs releasing if shared asset creation fails.
		if (target.handle.id)
			*ecs_emplace(it->stage, it->entities[i], VrxTarget, NULL) = target;
		if (!ok) {
			fail(it, SDL_GetError());
			return;
		}
	}
}

static void DestroyTargets(ecs_iter_t *it)
{
	// Flecs retires observers with singleton terms before deleting root
	// entities. Keep this observer alive until the SdlWindow removal hook.
	const VrxTarget *targets = ecs_field(it, VrxTarget, 0);
	VrxRenderer     *state   = ecs_singleton_get_mut(it->stage, VrxRenderer);
	if (ecs_should_quit(it->world)) {
		// All targets are closing. Drain the whole renderer before the first
		// window disappears, including any submission without a fence.
		destroy_renderer(state);
		return;
	}
	for (int i = 0; i < it->count; i++) {
		if (!vrx_renderer_release_target(state->renderer, targets[i].handle)) {
			fprintf(stderr, "VRX window release failed: %s\n", SDL_GetError());
			exit(EXIT_FAILURE);
		}
		if (it->event_id == ecs_id(SdlWindow))
			ecs_remove(it->stage, it->entities[i], VrxTarget);
	}
}

static void BeginFrame(ecs_iter_t *it)
{
	if (ecs_should_quit(it->world)) {
		ecs_iter_fini(it);
		return;
	}
	// Gather all tables before opening the one frame for this update.
	VrxRenderer           *state = ecs_singleton_get_mut(it->stage, VrxRenderer);
	const vrx_phase_desc_t phase = {VRX_PHASE_STRICT};
	vrx_pass_desc_t        passes[VRX_MAX_WINDOW_TARGETS];
	uint32_t               count = 0;
	while (ecs_iter_next(it)) {
		const SdlWindow *windows = ecs_field(it, SdlWindow, 0);
		VrxTarget       *targets = ecs_field(it, VrxTarget, 1);
		for (int i = 0; i < it->count; ++i) {
			VrxTarget *target = targets + i;
			// Viewports are in window coordinates, including on high-DPI displays.
			if (!SDL_GetWindowSize(windows[i].handle, &target->width, &target->height)) {
				ecs_iter_fini(it);
				fail(it, SDL_GetError());
				return;
			}
			target->pass    = count;
			passes[count++] = (vrx_pass_desc_t){
			.id = target->pass, .target = target->handle, .color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.05f, 0.06f, 0.09f, 1}}, .phases = &phase, .phase_count = 1};
		}
	}
	if (!count)
		return;
	if (!vrx_renderer_begin(state->renderer, &(vrx_frame_desc_t){passes, count})) {
		fail(it, SDL_GetError());
		return;
	}
	state->encoder   = vrx_renderer_encoder(state->renderer, 0);
	state->recording = true;
}

static void cancel_frame(ecs_iter_t *it, VrxRenderer *state, const char *reason)
{
	fail(it, reason);
	state->recording = false;
	if (!vrx_renderer_cancel(state->renderer))
		fprintf(stderr, "VRX cancellation failed: %s\n", SDL_GetError());
}

static rectangle_viewport_t window_viewport(const VrxTarget *target, Viewport view)
{
	// Map the camera's [-1, 1] coordinates into its part of the window.
	return (rectangle_viewport_t){
	.scale  = {view.width / target->width, view.height / target->height},
	.offset = {(2 * view.x + view.width) / target->width - 1,
	1 - (2 * view.y + view.height) / target->height}};
}

static rectangle_instance_t rectangle_instance(const Camera2 *camera, rectangle_viewport_t viewport,
const WorldTransform3 *world, Rectangle rectangle, Color color)
{
	// The first two columns of view_projection * world are the local axes.
	const float *v = camera->view_projection;
	const float *m = world->matrix;
	return (rectangle_instance_t){
	.basis    = {v[0] * m[0] + v[3] * m[1], v[1] * m[0] + v[4] * m[1],
	   v[0] * m[3] + v[3] * m[4], v[1] * m[3] + v[4] * m[4]},
	.center   = {v[0] * m[6] + v[3] * m[7] + v[6], v[1] * m[6] + v[4] * m[7] + v[7]},
	.size     = {rectangle.width, rectangle.height},
	.color    = {color.r, color.g, color.b, color.a},
	.viewport = viewport};
}

// One allocation and technique lookup per matched table and camera.
typedef struct {
	VrxRenderer           *state;
	const Camera2         *camera;
	const Color           *colors;
	const WorldTransform3 *transforms;
	rectangle_viewport_t   viewport;
	vrx_render_draw_t      draw;
	vrx_gring_slice_t      slice;
} QuadBatch;

static bool begin_quads(ecs_iter_t *it, QuadBatch *batch)
{
	const Camera2   *camera = ecs_field(it, Camera2, 7);
	const VrxTarget *target = ecs_field(it, VrxTarget, 8);
	VrxRenderer     *state  = ecs_field(it, VrxRenderer, 11);
	if (!state->recording || !camera->has_projection || !target->width || !target->height)
		return false;

	// Flecs evaluates the first DrawWith term only when $override is bound.
	const int8_t        override_mapping = 5, camera_mapping = 10;
	const DrawWith     *mapping   = ecs_field(it, DrawWith, ecs_field_is_set(it, override_mapping) ? override_mapping : camera_mapping);
	const VrxTechnique *technique = ecs_get(it->stage, mapping->technique, VrxTechnique);
	batch->state                  = state;
	batch->camera                 = camera;
	batch->colors                 = ecs_field(it, Color, 1);
	batch->transforms             = ecs_field(it, WorldTransform3, 2);
	batch->viewport               = window_viewport(target, camera->viewport);
	batch->draw                   = (vrx_render_draw_t){.pass = target->pass, .pipeline = technique->pipeline, .material = state->material};

	const vrx_allocation_t allocation = {VRX_ALLOC_INSTANCE, it->count, rectangle_layout};
	if (!vrx_renderer_alloc(state->renderer, &allocation, &batch->slice)) {
		cancel_frame(it, state, SDL_GetError());
		return false;
	}
	return true;
}

static bool record_quad(ecs_iter_t *it, QuadBatch *batch, int i, Rectangle bounds)
{
	rectangle_instance_t *instances = batch->slice.cpu_ptr;
	instances[i]                    = rectangle_instance(batch->camera, batch->viewport, &batch->transforms[i], bounds, batch->colors[i]);

	// All shape systems share the entity order within each pass.
	batch->draw.sequence       = (uint32_t)ecs_strip_generation(it->entities[i]);
	vrx_gcmd_indexed_t command = {
	.geometry       = batch->state->rectangle,
	.instances      = batch->slice.destination,
	.instance_owner = batch->slice.instance_owner,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE};
	command.instances.byte_offset += i * rectangle_layout.stride;
	command.instances.byte_size = rectangle_layout.stride;
	if (!vrx_render_indexed(batch->state->encoder, batch->draw, &command)) {
		cancel_frame(it, batch->state, vrx_encoder_error());
		return false;
	}
	return true;
}

static void DrawRectangles(ecs_iter_t *it)
{
	QuadBatch batch;
	if (!begin_quads(it, &batch))
		return;

	const Rectangle *rectangles = ecs_field(it, Rectangle, 0);
	for (int i = 0; i < it->count; i++) {
		if (!record_quad(it, &batch, i, rectangles[i]))
			return;
	}
}

static void DrawCircles(ecs_iter_t *it)
{
	QuadBatch batch;
	if (!begin_quads(it, &batch))
		return;

	const Circle *circles = ecs_field(it, Circle, 0);
	for (int i = 0; i < it->count; i++) {
		float diameter = 2 * circles[i].radius;
		if (!record_quad(it, &batch, i, (Rectangle){diameter, diameter}))
			return;
	}
}

static void EndFrame(ecs_iter_t *it)
{
	VrxRenderer *state = ecs_field(it, VrxRenderer, 0);
	if (!state->recording)
		return;
	state->recording = false;
	if (!vrx_renderer_end(state->renderer))
		fail(it, SDL_GetError());
}

static ecs_query_desc_t shape_query(ecs_entity_t shape)
{
	const ecs_id_t mapping = ecs_pair(ecs_id(DrawWith), shape);
	return (ecs_query_desc_t){
	.terms = {
	{.id = shape, .inout = EcsIn},
	{.id = ecs_id(Color), .inout = EcsIn},
	{.id = ecs_id(WorldTransform3), .inout = EcsIn},

	{.first.id = Scene, .src.id = EcsUp, .second.name = "$scene"},
	{.first.id = RenderProfile, .src.id = EcsSelf | EcsUp, .second.name = "$override", .oper = EcsOptional},
	{.id = mapping, .src.name = "$override", .inout = EcsIn},

	{.first.id = Views, .src.name = "$camera", .second.name = "$scene"},
	{.id = ecs_id(Camera2), .src.name = "$camera", .inout = EcsIn},
	{.id = ecs_id(VrxTarget), .src.name = "$camera", .src.id = EcsUp, .inout = EcsIn},
	{.first.id = RenderProfile, .src.name = "$camera", .second.name = "$profile"},
	{.id = mapping, .src.name = "$profile", .inout = EcsIn},

	{.id = ecs_id(VrxRenderer), .inout = EcsInOut},
	// An empty source declares access to techniques looked up by the callback.
	{.id = ecs_id(VrxTechnique), .src.id = EcsIsEntity, .inout = EcsIn},
	}};
}

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ECS_IMPORT(world, Scenes);
	ECS_IMPORT(world, Spatials);
	ECS_IMPORT(world, Shapes);
	ECS_IMPORT(world, Surfaces);
	ECS_IMPORT(world, Rendering);
	ECS_IMPORT(world, Sdl);

	ECS_COMPONENT_DEFINE(world, VrxTechnique);
	QuadRectangle = define_technique(world, "QuadRectangle", ecs_id(Rectangle), solid_rectangle_shader);
	SdfRectangle  = define_technique(world, "SdfRectangle", ecs_id(Rectangle), rounded_rectangle_shader);
	SdfCircle     = define_technique(world, "SdfCircle", ecs_id(Circle), circle_shader);

	ECS_TAG_DEFINE(world, VrxFailed);
	ecs_observer_init(world, &(ecs_observer_desc_t){
	                         .events      = {EcsOnAdd},
	                         .query.terms = {{.id = ecs_pair(RenderProfile, EcsWildcard)}},
	                         .callback    = ValidateProfile});
	ECS_COMPONENT_DEFINE(world, VrxRenderer);
	ecs_set_hooks(world, VrxRenderer, {.dtor = ecs_dtor(VrxRenderer)});
	ecs_add_id(world, ecs_id(VrxRenderer), EcsSingleton);
	ecs_singleton_set(world, VrxRenderer, {0});
	ECS_COMPONENT_DEFINE(world, VrxTarget);
	ecs_set_hooks(world, VrxTarget, {.flags = ECS_TYPE_HOOK_COPY_ILLEGAL | ECS_TYPE_HOOK_COPY_CTOR_ILLEGAL});
	ecs_observer_init(world, &(ecs_observer_desc_t){
	                         .events      = {EcsOnRemove},
	                         .query.terms = {{.id = ecs_id(VrxTarget)}, {.id = ecs_id(SdlWindow)}},
	                         .callback    = DestroyTargets});

	ecs_system_init(world, &(ecs_system_desc_t){
	                       .entity      = ecs_entity(world, {.name = "CreateTargets"}),
	                       .phase       = EcsPostLoad,
	                       .query.terms = {
	                       {.id = ecs_id(SdlWindow), .inout = EcsIn},
	                       {.id = ecs_id(VrxTarget), .oper = EcsNot, .inout = EcsOut},
	                       {.id = ecs_id(VrxRenderer), .inout = EcsInOut},
	                       {.id = ecs_id(VrxTechnique), .src.id = EcsIsEntity, .inout = EcsOut},
	                       },
	                       .callback = CreateTargets});

	ecs_system_init(world, &(ecs_system_desc_t){
	                       .phase       = EcsPreStore,
	                       .query.terms = {
	                       {.id = ecs_id(SdlWindow), .inout = EcsIn},
	                       {.id = ecs_id(VrxTarget), .inout = EcsInOut},
	                       {.id = ecs_id(VrxRenderer), .inout = EcsInOut},
	                       },
	                       .run = BeginFrame});

	ecs_system_init(world, &(ecs_system_desc_t){
	                       .entity   = ecs_entity(world, {.name = "DrawRectangles"}),
	                       .phase    = EcsOnStore,
	                       .query    = shape_query(ecs_id(Rectangle)),
	                       .callback = DrawRectangles});

	ecs_system_init(world, &(ecs_system_desc_t){
	                       .entity   = ecs_entity(world, {.name = "DrawCircles"}),
	                       .phase    = EcsOnStore,
	                       .query    = shape_query(ecs_id(Circle)),
	                       .callback = DrawCircles});

	ecs_system_init(world, &(ecs_system_desc_t){
	                       .entity      = ecs_entity(world, {.name = "EndFrame"}),
	                       .phase       = EcsPostFrame,
	                       .query.terms = {{.id = ecs_id(VrxRenderer), .inout = EcsInOut}},
	                       .callback    = EndFrame});
}
