#include "Vrx.h"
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
	int           width, height;
	bool          recording;
} VrxTarget;

static ECS_COMPONENT_DECLARE(VrxTarget);
ECS_TAG_DECLARE(VrxFailed);

static void fail(ecs_iter_t *it, const char *reason)
{
	fprintf(stderr, "Flecs VRX failed: %s\n", reason);
	ecs_singleton_add(it->stage, VrxFailed);
	ecs_quit(it->world);
	it->interrupted_by = it->system;
}

static void destroy_target(VrxTarget *target)
{
	if (vrx_renderer_destroy(target->renderer))
		return;

	// A failed fence wait retains the renderer. Drain the device before retrying.
	if (!SDL_WaitForGPUIdle(vrx_sdlgpu_device(target->renderer)) ||
	    !vrx_renderer_destroy(target->renderer)) {
		// The window must outlive the renderer, even during world teardown.
		fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
		exit(EXIT_FAILURE);
	}
}

static void CreateTargets(ecs_iter_t *it)
{
	const SdlWindow *windows = ecs_field(it, SdlWindow, 0);
	for (int i = 0; i < it->count; i++) {
		SDL_Window *window = windows[i].handle;
		VrxTarget   target = {0};
		target.renderer    = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window});
		if (!target.renderer ||
		    !rectangle_mesh(target.renderer, &target.rectangle) ||
		    !rectangle_pipeline(target.renderer, window, &target.pipeline) ||
		    !vrx_sdlgpu_material(target.renderer, &(vrx_sdlgpu_material_t){0}, &target.material)) {
			fail(it, SDL_GetError());
			destroy_target(&target);
			return;
		}
		*ecs_emplace(it->stage, it->entities[i], VrxTarget, NULL) = target;
	}
}

static void DestroyTargets(ecs_iter_t *it)
{
	// OnRemove observers run before the SdlWindow hook destroys the window.
	VrxTarget *targets = ecs_field(it, VrxTarget, 0);
	for (int i = 0; i < it->count; i++) {
		destroy_target(&targets[i]);
		if (it->event_id == ecs_id(SdlWindow))
			ecs_remove(it->stage, it->entities[i], VrxTarget);
	}
}

static void BeginFrame(ecs_iter_t *it)
{
	const SdlWindow       *windows = ecs_field(it, SdlWindow, 0);
	VrxTarget             *targets = ecs_field(it, VrxTarget, 1);
	const vrx_phase_desc_t phase   = {VRX_PHASE_STRICT};
	const vrx_pass_desc_t  pass    = {
	    .color       = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.05f, 0.06f, 0.09f, 1}},
	    .phases      = &phase,
	    .phase_count = 1};

	for (int i = 0; i < it->count; i++) {
		VrxTarget *target = &targets[i];
		// Camera viewports are in window coordinates, including on high-DPI displays.
		if (!SDL_GetWindowSize(windows[i].handle, &target->width, &target->height)) {
			fail(it, SDL_GetError());
			return;
		}
		if (!target->width || !target->height)
			continue;

		if (!vrx_renderer_begin(target->renderer, &(vrx_frame_desc_t){&pass, 1})) {
			fail(it, SDL_GetError());
			return;
		}
		target->encoder   = vrx_renderer_encoder(target->renderer, 0);
		target->recording = true;
	}
}

static void cancel_frame(ecs_iter_t *it, VrxTarget *target, const char *reason)
{
	fail(it, reason);
	target->recording = false;
	if (!vrx_renderer_cancel(target->renderer))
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

static bool record_rectangle(VrxTarget *target, const vrx_gring_slice_t *slice, int index, ecs_entity_t entity)
{
	// One logical draw per live entity lets VRX restore painter order across tables.
	vrx_render_draw_t  draw    = {.pipeline = target->pipeline, .material = target->material, .sequence = (uint32_t)ecs_strip_generation(entity)};
	vrx_gcmd_indexed_t command = {
	.geometry       = target->rectangle,
	.instances      = slice->destination,
	.instance_owner = slice->instance_owner,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE};
	command.instances.byte_offset += index * rectangle_layout.stride;
	command.instances.byte_size = rectangle_layout.stride;
	return vrx_render_indexed(target->encoder, draw, &command);
}

static void DrawRectangles(ecs_iter_t *it)
{
	const Rectangle       *rectangles = ecs_field(it, Rectangle, 0);
	const Color           *colors     = ecs_field(it, Color, 1);
	const WorldTransform3 *transforms = ecs_field(it, WorldTransform3, 2);
	const Camera2         *camera     = ecs_field(it, Camera2, 3);
	VrxTarget             *target     = ecs_field(it, VrxTarget, 4);
	if (!camera->has_projection || !target->recording)
		return;

	const rectangle_viewport_t viewport   = window_viewport(target, camera->viewport);
	const vrx_allocation_t     allocation = {VRX_ALLOC_INSTANCE, it->count, rectangle_layout};
	vrx_gring_slice_t          slice;
	if (!vrx_renderer_alloc(target->renderer, &allocation, &slice)) {
		cancel_frame(it, target, SDL_GetError());
		return;
	}

	rectangle_instance_t *instances = slice.cpu_ptr;
	for (int i = 0; i < it->count; i++) {
		instances[i] = rectangle_instance(camera, viewport, &transforms[i], rectangles[i], colors[i]);
		if (!record_rectangle(target, &slice, i, it->entities[i])) {
			cancel_frame(it, target, vrx_encoder_error());
			return;
		}
	}
}

static void EndFrame(ecs_iter_t *it)
{
	VrxTarget *targets = ecs_field(it, VrxTarget, 0);
	for (int i = 0; i < it->count; i++) {
		VrxTarget *target = &targets[i];
		if (!target->recording)
			continue;

		target->recording = false;
		if (!vrx_renderer_end(target->renderer)) {
			fail(it, SDL_GetError());
			return;
		}
	}
}

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ECS_IMPORT(world, Spatials);
	ECS_IMPORT(world, Shapes);
	ECS_IMPORT(world, Surfaces);
	ECS_IMPORT(world, Sdl);

	ECS_TAG_DEFINE(world, VrxFailed);
	ECS_COMPONENT_DEFINE(world, VrxTarget);
	ecs_set_hooks(world, VrxTarget, {.flags = ECS_TYPE_HOOK_COPY_ILLEGAL | ECS_TYPE_HOOK_COPY_CTOR_ILLEGAL});
	ecs_observer(world, {.events     = {EcsOnRemove},
	                    .query.terms = {{.id = ecs_id(VrxTarget)}, {.id = ecs_id(SdlWindow)}},
	                    .callback    = DestroyTargets});

	ECS_SYSTEM(world, CreateTargets, EcsPostLoad, [in] sdl.SdlWindow, [out] !VrxTarget);
	ECS_SYSTEM(world, BeginFrame, EcsPreStore, [in] sdl.SdlWindow, [inout] VrxTarget);
	ECS_SYSTEM(world, DrawRectangles, EcsOnStore,
	[in] shapes.Rectangle,
	[in] shapes.Color,
	[in] spatials.WorldTransform3,
	[in] surfaces.Camera2(up),
	[inout] VrxTarget(up));
	ECS_SYSTEM(world, EndFrame, EcsPostFrame, [inout] VrxTarget);
}
