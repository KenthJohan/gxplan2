#include "Rendering.h"

ECS_COMPONENT_DECLARE(DrawWith);
ECS_TAG_DECLARE(RenderProfile);

void RenderingImport(ecs_world_t *world)
{
	ECS_MODULE(world, Rendering);
	ECS_COMPONENT_DEFINE(world, DrawWith);
	ecs_add_pair(world, ecs_id(DrawWith), EcsOnInstantiate, EcsInherit);

	ECS_TAG_DEFINE(world, RenderProfile);
	ecs_add_id(world, RenderProfile, EcsExclusive);
	ecs_add_id(world, RenderProfile, EcsPairIsTag);
}
