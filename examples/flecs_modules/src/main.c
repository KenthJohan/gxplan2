#include "Spatials.h"
#include "Shapes.h"
#include "Surfaces.h"
#include "Sdl.h"
#include "Vrx.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long frame_limit(int argc, char **argv)
{
	if (argc == 1)
		return 0;
	if (argc != 3 || strcmp(argv[1], "--frames"))
		return -1;

	char *end;
	errno       = 0;
	long frames = strtol(argv[2], &end, 10);
	return !errno && !*end && frames > 0 ? frames : -1;
}

int main(int argc, char **argv)
{
	long frames = frame_limit(argc, argv);
	if (frames < 0) {
		fprintf(stderr, "Usage: %s [--frames N]\n", argv[0]);
		return 1;
	}

	ecs_world_t *world = ecs_init();
	ECS_IMPORT(world, Vrx);

	ecs_entity_t window = ecs_entity(world, {.name = "Flecs modules"});
	ecs_set(world, window, Window, {.width = 960, .height = 720});

	ecs_entity_t camera = ecs_entity(world, {.name = "Camera", .parent = window});
	ecs_set(world, camera, Camera2, {.viewport = {.x = 80, .y = 60, .width = 800, .height = 600}, .zoom = 1.0f});
	ecs_set(world, camera, Position2, {.x = 400, .y = 300});

	ecs_entity_t group = ecs_entity(world, {.name = "Group", .parent = camera});
	ecs_set(world, group, Position2, {.x = 400, .y = 300});
	ecs_add(world, group, WorldTransform3);

	ecs_entity_t rectangle = ecs_entity(world, {.name = "Rectangle", .parent = group});
	ecs_set(world, rectangle, Position2, {.x = -200, .y = 0});
	ecs_add(world, rectangle, WorldTransform3);
	ecs_set(world, rectangle, Rectangle, {.width = 160, .height = 100});
	ecs_set(world, rectangle, Color, {.r = 0.2f, .g = 0.5f, .b = 1.0f, .a = 1.0f});

	ecs_entity_t circle = ecs_entity(world, {.name = "Circle", .parent = group});
	ecs_set(world, circle, Position2, {.x = 200, .y = 0});
	ecs_add(world, circle, WorldTransform3);
	ecs_set(world, circle, Circle, {.radius = 60});
	ecs_set(world, circle, Color, {.r = 1.0f, .g = 0.5f, .b = 0.2f, .a = 1.0f});

	ecs_set_target_fps(world, 60);
	while (ecs_progress(world, 0)) {
		if (frames > 0 && --frames == 0)
			break;
	}

	bool failed = ecs_singleton_has(world, SdlFailed);
	return ecs_fini(world) || failed;
}
