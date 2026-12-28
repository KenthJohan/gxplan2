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

static void DrawRectangles(ecs_iter_t *it)
{
	for (int i = 0; i < it->count; i++) {
		char *path = ecs_get_path(it->world, it->entities[i]);
		printf("DrawRectangles  %s\n", path);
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
	[in] surfaces.Camera2($camera),
	[in] spatials.Position2($camera),
	[in] VrxTarget(up),
	ChildOf($this, $group, $camera));
}
