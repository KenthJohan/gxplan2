#include "Scenes.h"

ECS_TAG_DECLARE(Scene);

void ScenesImport(ecs_world_t *world)
{
	ECS_MODULE(world, Scenes);
	ECS_TAG_DEFINE(world, Scene);
	ecs_add_id(world, Scene, EcsExclusive);
	ecs_add_id(world, Scene, EcsPairIsTag);
	// Scene queries also match scene types defined later with IsA.
	ecs_add_id(world, Scene, EcsInheritable);
}
