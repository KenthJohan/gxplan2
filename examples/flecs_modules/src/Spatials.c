#include "Spatials.h"

ECS_COMPONENT_DECLARE(Position2);
ECS_COMPONENT_DECLARE(WorldTransform3);

static void UpdateWorldTransforms(ecs_iter_t *it)
{
	const Position2       *positions  = ecs_field(it, Position2, 0);
	WorldTransform3       *transforms = ecs_field(it, WorldTransform3, 1);
	const WorldTransform3 *parent     = ecs_field(it, WorldTransform3, 2);

	// With translation alone, composing transforms adds their offsets.
	const float x = parent ? parent->matrix[6] : 0;
	const float y = parent ? parent->matrix[7] : 0;
	for (int i = 0; i < it->count; i++) {
		transforms[i] = (WorldTransform3){.matrix = {
		                                  1, 0, 0,
		                                  0, 1, 0,
		                                  x + positions[i].x, y + positions[i].y, 1}};
	}
}

static void PositionRemoved(ecs_iter_t *it)
{
	for (int i = 0; i < it->count; i++)
		ecs_remove(it->stage, it->entities[i], WorldTransform3);
}

void SpatialsImport(ecs_world_t *world)
{
	ECS_MODULE(world, Spatials);
	ECS_COMPONENT_DEFINE(world, Position2);
	ECS_COMPONENT_DEFINE(world, WorldTransform3);

	ecs_add_pair(world, ecs_id(Position2), EcsWith, ecs_id(WorldTransform3));
	ecs_observer(world, {.events     = {EcsOnRemove},
	                    .query.terms = {{.id = ecs_id(Position2)}},
	                    .callback    = PositionRemoved});

	ecs_system(world, {.phase      = EcsPostUpdate,
	                  .query.terms = {
	                  {.id = ecs_id(Position2), .inout = EcsIn},
	                  {.id = ecs_id(WorldTransform3), .inout = EcsOut},
	                  {.id = ecs_id(WorldTransform3), .inout = EcsIn, .src.id = EcsCascade, .oper = EcsOptional}},
	                  .callback = UpdateWorldTransforms});
}
