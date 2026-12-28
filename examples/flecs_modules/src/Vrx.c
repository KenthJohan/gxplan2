#include "Vrx.h"
#include "Scenes.h"
#include "Spatials.h"
#include "Shapes.h"
#include "Surfaces.h"
#include "Sdl.h"
#include "../../../support/rendering/rectangle.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
	vrx_renderer_t       *renderer;
	vrx_geometry_t        rectangle;
	vrx_pipeline_handle_t pipeline;
	vrx_material_handle_t material;

	vrx_encoder_t encoder;
	bool          recording;
} VrxRenderer;

typedef struct {
	vrx_target_handle_t handle;
	uint32_t            pass;
	int                 width, height;
} VrxTarget;

static ECS_COMPONENT_DECLARE(VrxRenderer);
static ECS_COMPONENT_DECLARE(VrxTarget);
ECS_TAG_DECLARE(VrxFailed);

static void fail(ecs_iter_t *it, const char *reason)
{
	fprintf(stderr, "Flecs VRX failed: %s\n", reason);
	ecs_singleton_add(it->stage, VrxFailed);
	ecs_quit(it->world);
	it->interrupted_by = it->system;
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

static bool register_window(VrxRenderer *state, SDL_Window *window, vrx_target_handle_t *out)
{
	if (state->renderer)
		return vrx_sdlgpu_register_window(state->renderer, window, out);

	state->renderer = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window});
	if (!state->renderer)
		return false;
	*out = vrx_renderer_default_target(state->renderer);
	return rectangle_mesh(state->renderer, &state->rectangle) &&
	       rectangle_pipeline(state->renderer, window, &state->pipeline) &&
	       vrx_sdlgpu_material(state->renderer, &(vrx_sdlgpu_material_t){0}, &state->material);
}

static void CreateTargets(ecs_iter_t *it)
{
	const SdlWindow *windows = ecs_field(it, SdlWindow, 0);
	VrxRenderer     *state   = ecs_field(it, VrxRenderer, 2);
	for (int i = 0; i < it->count; i++) {
		VrxTarget target = {0};
		bool      ok     = register_window(state, windows[i].handle, &target.handle);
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

static bool record_rectangle(const VrxRenderer *state, uint32_t pass, const vrx_gring_slice_t *slice, int index, ecs_entity_t entity)
{
	// Each pass has its own sequence space, so both views can use the same entity IDs.
	vrx_render_draw_t  draw    = {.pass = pass, .pipeline = state->pipeline, .material = state->material, .sequence = (uint32_t)ecs_strip_generation(entity)};
	vrx_gcmd_indexed_t command = {
	.geometry       = state->rectangle,
	.instances      = slice->destination,
	.instance_owner = slice->instance_owner,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE};
	command.instances.byte_offset += index * rectangle_layout.stride;
	command.instances.byte_size = rectangle_layout.stride;
	return vrx_render_indexed(state->encoder, draw, &command);
}

static bool record_rectangle_table(ecs_iter_t *it, VrxRenderer *state, const Camera2 *camera, const VrxTarget *target)
{
	const Rectangle       *rectangles = ecs_field(it, Rectangle, 0);
	const Color           *colors     = ecs_field(it, Color, 1);
	const WorldTransform3 *transforms = ecs_field(it, WorldTransform3, 2);

	const rectangle_viewport_t viewport   = window_viewport(target, camera->viewport);
	const vrx_allocation_t     allocation = {VRX_ALLOC_INSTANCE, it->count, rectangle_layout};
	vrx_gring_slice_t          slice;
	if (!vrx_renderer_alloc(state->renderer, &allocation, &slice)) {
		cancel_frame(it, state, SDL_GetError());
		return false;
	}

	rectangle_instance_t *instances = slice.cpu_ptr;
	for (int i = 0; i < it->count; i++) {
		instances[i] = rectangle_instance(camera, viewport, &transforms[i], rectangles[i], colors[i]);
		if (!record_rectangle(state, target->pass, &slice, i, it->entities[i])) {
			cancel_frame(it, state, vrx_encoder_error());
			return false;
		}
	}
	return true;
}

static void DrawRectangles(ecs_iter_t *it)
{
	VrxRenderer *state = ecs_field(it, VrxRenderer, 4);
	if (!state->recording)
		return;

	// Scene(up) supplies the nearest scene root for the whole rectangle table.
	ecs_entity_t scene = ecs_field_src(it, 3);
	ecs_iter_t   views = ecs_query_iter(it->stage, it->ctx);
	ecs_iter_set_group(&views, scene);
	while (ecs_query_next(&views)) {
		const Camera2   *cameras = ecs_field(&views, Camera2, 0);
		const VrxTarget *target  = ecs_field(&views, VrxTarget, 1);
		if (!target->width || !target->height)
			continue;
		for (int i = 0; i < views.count; i++) {
			if (!cameras[i].has_projection)
				continue;
			if (!record_rectangle_table(it, state, &cameras[i], target)) {
				ecs_iter_fini(&views);
				return;
			}
		}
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

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ECS_IMPORT(world, Scenes);
	ECS_IMPORT(world, Spatials);
	ECS_IMPORT(world, Shapes);
	ECS_IMPORT(world, Surfaces);
	ECS_IMPORT(world, Sdl);

	ECS_TAG_DEFINE(world, VrxFailed);
	ECS_COMPONENT_DEFINE(world, VrxRenderer);
	ecs_set_hooks(world, VrxRenderer, {.dtor = ecs_dtor(VrxRenderer)});
	ecs_add_id(world, ecs_id(VrxRenderer), EcsSingleton);
	ecs_singleton_set(world, VrxRenderer, {0});
	ECS_COMPONENT_DEFINE(world, VrxTarget);
	ecs_set_hooks(world, VrxTarget, {.flags = ECS_TYPE_HOOK_COPY_ILLEGAL | ECS_TYPE_HOOK_COPY_CTOR_ILLEGAL});
	ecs_observer(world, {.events     = {EcsOnRemove},
	                    .query.terms = {{.id = ecs_id(VrxTarget)}, {.id = ecs_id(SdlWindow)}},
	                    .callback    = DestroyTargets});

	ECS_SYSTEM(world, CreateTargets, EcsPostLoad, [in] sdl.SdlWindow, [out] !VrxTarget, [inout] VrxRenderer);
	ecs_system(world, {.phase      = EcsPreStore,
	                  .query.terms = {{.id = ecs_id(SdlWindow), .inout = EcsIn}, {.id = ecs_id(VrxTarget), .inout = EcsInOut},
	                  {.id = ecs_id(VrxRenderer), .inout = EcsInOut}},
	                  .run         = BeginFrame});

	ecs_query_t *cameras_by_scene = ecs_query(world, {.entity  = ecs_entity(world, {.name = "CamerasByScene"}),
	                                                 .expr     = "[in] surfaces.Camera2, [in] VrxTarget(up), (surfaces.Views, *)",
	                                                 .group_by = Views});
	// The last three terms declare the nested query's reads to the pipeline.
	ecs_system(world, {.entity    = ecs_entity(world, {.name = "DrawRectangles"}),
	                  .phase      = EcsOnStore,
	                  .query.expr = "[in] shapes.Rectangle, [in] shapes.Color, [in] spatials.WorldTransform3, "
	                                "scenes.Scene(up), [inout] VrxRenderer, "
	                                "[in] surfaces.Camera2(), [in] VrxTarget(), [in] surfaces.Views(#0, *)",
	                  .ctx        = cameras_by_scene,
	                  .callback   = DrawRectangles});
	ECS_SYSTEM(world, EndFrame, EcsPostFrame, [inout] VrxRenderer);
}
