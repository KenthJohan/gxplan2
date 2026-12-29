#include "Rendering.h"

ECS_COMPONENT_DECLARE(DrawWith);

void RenderingImport(ecs_world_t *world)
{
	ECS_MODULE(world, Rendering);
	ECS_COMPONENT_DEFINE(world, DrawWith);
	ecs_add_pair(world, ecs_id(DrawWith), EcsOnInstantiate, EcsInherit);
}
