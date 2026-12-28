#include "Scenes.h"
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

static ecs_entity_t create_shape(ecs_world_t *world, ecs_entity_t group, const char *name, Position2 position, Color color)
{
	ecs_entity_t entity = ecs_entity(world, {.name = name, .parent = group});
	ecs_set_ptr(world, entity, Position2, &position);
	ecs_add(world, entity, WorldTransform3);
	ecs_set_ptr(world, entity, Color, &color);
	return entity;
}

static void create_view(ecs_world_t *world, ecs_entity_t scene, const char *title, float zoom)
{
	ecs_entity_t window = ecs_entity(world, {.name = title});
	ecs_set(world, window, Window, {.width = 960, .height = 720});

	ecs_entity_t camera = ecs_entity(world, {.name = "Camera", .parent = window});
	ecs_add_pair(world, camera, Views, scene);
	ecs_set(world, camera, Camera2, {.viewport = {.x = 80, .y = 60, .width = 800, .height = 600}, .zoom = zoom});
	ecs_set(world, camera, Position2, {.x = 400, .y = 300});
}

static ecs_entity_t create_scene(ecs_world_t *world, const char *name)
{
	ecs_entity_t scene = ecs_entity(world, {.name = name});
	ecs_add_pair(world, scene, Scene, scene);

	ecs_entity_t group = ecs_entity(world, {.name = "Group", .parent = scene});
	ecs_set(world, group, Position2, {.x = 400, .y = 300});
	ecs_add(world, group, WorldTransform3);

	ecs_entity_t rectangle = create_shape(world, group, "Rectangle", (Position2){-200, 0}, (Color){0.2f, 0.5f, 1.0f, 1.0f});
	ecs_set(world, rectangle, Rectangle, {.width = 160, .height = 100});

	ecs_entity_t wide = create_shape(world, group, "WideRectangle", (Position2){200, -180}, (Color){0.1f, 0.8f, 0.6f, 1.0f});
	ecs_set(world, wide, Rectangle, {.width = 220, .height = 70});

	ecs_entity_t tall = create_shape(world, group, "TallRectangle", (Position2){200, 180}, (Color){0.7f, 0.3f, 0.9f, 1.0f});
	ecs_set(world, tall, Rectangle, {.width = 90, .height = 150});

	ecs_entity_t circle = create_shape(world, group, "Circle", (Position2){200, 0}, (Color){1.0f, 0.5f, 0.2f, 1.0f});
	ecs_set(world, circle, Circle, {.radius = 60});

	ecs_entity_t small = create_shape(world, group, "SmallCircle", (Position2){-200, -180}, (Color){1.0f, 0.8f, 0.2f, 1.0f});
	ecs_set(world, small, Circle, {.radius = 40});

	ecs_entity_t large = create_shape(world, group, "LargeCircle", (Position2){-200, 180}, (Color){0.9f, 0.2f, 0.3f, 1.0f});
	ecs_set(world, large, Circle, {.radius = 80});
	return scene;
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

	ecs_entity_t scene = create_scene(world, "MainScene");
	create_view(world, scene, "Flecs modules", 1.0f);
	create_view(world, scene, "Flecs modules - overview", 0.65f);

	ecs_set_target_fps(world, 60);
	while (ecs_progress(world, 0)) {
		if (frames > 0 && --frames == 0)
			break;
	}

	bool failed = ecs_singleton_has(world, SdlFailed) || ecs_singleton_has(world, VrxFailed);
	return ecs_fini(world) || failed;
}
