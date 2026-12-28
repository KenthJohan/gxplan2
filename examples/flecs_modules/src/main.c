#include "Scenes.h"
#include "Spatials.h"
#include "Shapes.h"
#include "Surfaces.h"
#include "Rendering.h"
#include "Sdl.h"
#include "Vrx.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	long        frames;
	const char *main_profile;
	const char *second_profile;
	bool        compare;
	bool        mixed;
} Options;

static bool parse_options(int argc, char **argv, Options *options)
{
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--frames") && i + 1 < argc && !options->frames) {
			char *end;
			errno           = 0;
			options->frames = strtol(argv[++i], &end, 10);
			if (errno || *end || options->frames <= 0)
				return false;
		} else if (!strcmp(argv[i], "--compare") && i + 2 < argc && !options->compare) {
			options->compare        = true;
			options->main_profile   = argv[++i];
			options->second_profile = argv[++i];
		} else if (!strcmp(argv[i], "--mixed") && !options->mixed) {
			options->mixed = true;
		} else {
			return false;
		}
	}
	return true;
}

static ecs_entity_t create_profiles(ecs_world_t *world)
{
	ecs_entity_t profiles = ecs_entity(world, {.name = "Profiles"});
	ecs_entity_t standard = ecs_entity(world, {.name = "Standard", .parent = profiles});
	ecs_set_pair(world, standard, DrawWith, ecs_id(Rectangle), {.technique = QuadRectangle});
	ecs_set_pair(world, standard, DrawWith, ecs_id(Circle), {.technique = SdfCircle});

	ecs_entity_t rounded = ecs_entity(world, {.name = "Rounded", .parent = profiles});
	ecs_add_pair(world, rounded, EcsIsA, standard);
	ecs_set_pair(world, rounded, DrawWith, ecs_id(Rectangle), {.technique = SdfRectangle});
	return profiles;
}

static ecs_entity_t select_profile(ecs_world_t *world, ecs_entity_t profiles, const char *name)
{
	ecs_entity_t profile = ecs_lookup_child(world, profiles, name);
	if (!profile)
		fprintf(stderr, "Unknown rendering profile '%s'\n", name);
	return profile;
}

static ecs_entity_t create_shape(ecs_world_t *world, ecs_entity_t group, const char *name, Position2 position, Color color)
{
	ecs_entity_t entity = ecs_entity(world, {.name = name, .parent = group});
	ecs_set_ptr(world, entity, Position2, &position);
	ecs_add(world, entity, WorldTransform3);
	ecs_set_ptr(world, entity, Color, &color);
	return entity;
}

static void create_view(ecs_world_t *world, ecs_entity_t scene, ecs_entity_t profile, const char *view, float zoom)
{
	char title[128];
	snprintf(title, sizeof(title), "Flecs modules - %s (%s)", view, ecs_get_name(world, profile));
	ecs_entity_t window = ecs_entity(world, {.name = title});
	ecs_set(world, window, Window, {.width = 960, .height = 720});

	ecs_entity_t camera = ecs_entity(world, {.name = "Camera", .parent = window});
	ecs_add_pair(world, camera, Views, scene);
	ecs_add_pair(world, camera, RenderProfile, profile);
	ecs_set(world, camera, Camera2, {.viewport = {.x = 80, .y = 60, .width = 800, .height = 600}, .zoom = zoom});
	ecs_set(world, camera, Position2, {.x = 400, .y = 300});
}

static ecs_entity_t create_scene(ecs_world_t *world, const char *name, ecs_entity_t column_profile, ecs_entity_t tall_profile)
{
	ecs_entity_t scene = ecs_entity(world, {.name = name});
	ecs_add_pair(world, scene, Scene, scene);

	ecs_entity_t group = ecs_entity(world, {.name = "Group", .parent = scene});
	ecs_set(world, group, Position2, {.x = 400, .y = 300});
	ecs_add(world, group, WorldTransform3);

	ecs_entity_t rectangle = create_shape(world, group, "Rectangle", (Position2){-200, 0}, (Color){0.2f, 0.5f, 1.0f, 1.0f});
	ecs_set(world, rectangle, Rectangle, {.width = 160, .height = 100});

	ecs_entity_t column = group;
	if (column_profile) {
		column = ecs_entity(world, {.name = "RightColumn", .parent = group});
		ecs_add_pair(world, column, RenderProfile, column_profile);
	}

	ecs_entity_t wide = create_shape(world, column, "WideRectangle", (Position2){200, -180}, (Color){0.1f, 0.8f, 0.6f, 1.0f});
	ecs_set(world, wide, Rectangle, {.width = 220, .height = 70});

	ecs_entity_t tall = create_shape(world, column, "TallRectangle", (Position2){200, 180}, (Color){0.7f, 0.3f, 0.9f, 1.0f});
	ecs_set(world, tall, Rectangle, {.width = 90, .height = 150});
	if (tall_profile)
		ecs_add_pair(world, tall, RenderProfile, tall_profile);

	ecs_entity_t circle = create_shape(world, column, "Circle", (Position2){200, 0}, (Color){1.0f, 0.5f, 0.2f, 1.0f});
	ecs_set(world, circle, Circle, {.radius = 60});

	ecs_entity_t small = create_shape(world, group, "SmallCircle", (Position2){-200, -180}, (Color){1.0f, 0.8f, 0.2f, 1.0f});
	ecs_set(world, small, Circle, {.radius = 40});

	ecs_entity_t large = create_shape(world, group, "LargeCircle", (Position2){-200, 180}, (Color){0.9f, 0.2f, 0.3f, 1.0f});
	ecs_set(world, large, Circle, {.radius = 80});
	return scene;
}

int main(int argc, char **argv)
{
	Options options = {.main_profile = "Standard", .second_profile = "Rounded"};
	if (!parse_options(argc, argv, &options)) {
		fprintf(stderr, "Usage: %s [--mixed] [--compare PROFILE_A PROFILE_B] [--frames N]\n", argv[0]);
		return 1;
	}

	ecs_world_t *world = ecs_init();
	ECS_IMPORT(world, Vrx);

	ecs_entity_t profiles = create_profiles(world);
	ecs_entity_t first    = select_profile(world, profiles, options.main_profile);
	ecs_entity_t second   = select_profile(world, profiles, options.second_profile);
	ecs_entity_t column   = options.mixed ? select_profile(world, profiles, "Rounded") : 0;
	ecs_entity_t tall     = options.mixed ? select_profile(world, profiles, "Standard") : 0;
	if (!first || !second || (options.mixed && (!column || !tall))) {
		ecs_fini(world);
		return 1;
	}

	ecs_entity_t scene = create_scene(world, "MainScene", column, tall);
	create_view(world, scene, first, "main", 1.0f);
	create_view(world, scene, second, options.compare ? "comparison" : "overview", options.compare ? 1.0f : 0.65f);

	ecs_set_target_fps(world, 60);
	while (!ecs_should_quit(world) && ecs_progress(world, 0)) {
		if (options.frames > 0 && --options.frames == 0)
			break;
	}

	bool failed = ecs_singleton_has(world, SdlFailed) || ecs_singleton_has(world, VrxFailed);
	return ecs_fini(world) || failed;
}
