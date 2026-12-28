#include "Vrx.h"
#include "Spatials.h"
#include "Shapes.h"
#include "Surfaces.h"
#include "Sdl.h"
#include <stdio.h>

static ECS_TAG_DECLARE(VrxTarget);

static void WindowTarget(ecs_iter_t *it)
{
	for (int i = 0; i < it->count; i++) {
		if (it->event == EcsOnAdd)
			ecs_add(it->stage, it->entities[i], VrxTarget);
		else
			ecs_remove(it->stage, it->entities[i], VrxTarget);
	}
}

static void print_matrix(const char *name, const float m[9])
{
	// Display the column-major matrix as rows.
	printf("  %-15s  [%g %g %g] [%g %g %g] [%g %g %g]\n", name,
	m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]);
}

static void DrawRectangles(ecs_iter_t *it)
{
	const Rectangle       *rectangles = ecs_field(it, Rectangle, 0);
	const Color           *colors     = ecs_field(it, Color, 1);
	const WorldTransform3 *transforms = ecs_field(it, WorldTransform3, 2);

	// All rectangles in this result share one camera and target.
	const Camera2 *camera = ecs_field(it, Camera2, 3);
	if (!camera->has_projection)
		return;

	const Viewport *viewport    = &camera->viewport;
	ecs_entity_t    target      = ecs_field_src(it, 4);
	char           *target_path = ecs_get_path(it->world, target);

	puts("DrawRectangles");
	printf("  VrxTarget        %s\n", target_path);
	printf("  Camera2          viewport=(%g, %g, %g, %g) zoom=%g rotation=%g rad\n",
	viewport->x, viewport->y, viewport->width, viewport->height, camera->zoom, camera->rotation);
	print_matrix("view_projection", camera->view_projection);
	ecs_os_free(target_path);

	for (int i = 0; i < it->count; i++) {
		char *path = ecs_get_path(it->world, it->entities[i]);

		printf("  Entity           %s\n", path);
		printf("  Rectangle        width=%g height=%g\n", rectangles[i].width, rectangles[i].height);
		printf("  Color            rgba=(%g, %g, %g, %g)\n", colors[i].r, colors[i].g, colors[i].b, colors[i].a);
		print_matrix("WorldTransform3", transforms[i].matrix);
		ecs_os_free(path);
	}
}

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ECS_IMPORT(world, Spatials);
	ECS_IMPORT(world, Shapes);
	ECS_IMPORT(world, Surfaces);
	ECS_IMPORT(world, Sdl);

	ECS_TAG_DEFINE(world, VrxTarget);
	ecs_observer(world, {.events        = {EcsOnAdd, EcsOnRemove},
	                    .query.terms    = {{.id = ecs_id(SdlWindow)}},
	                    .yield_existing = true,
	                    .callback       = WindowTarget});

	ECS_SYSTEM(world, DrawRectangles, EcsOnStore,
	[in] shapes.Rectangle,
	[in] shapes.Color,
	[in] spatials.WorldTransform3,
	[in] surfaces.Camera2(up),
	[in] VrxTarget(up));
}
