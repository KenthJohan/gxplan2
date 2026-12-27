#include "Surfaces.h"

ECS_COMPONENT_DECLARE(Window);
ECS_COMPONENT_DECLARE(Texture);

void SurfacesImport(ecs_world_t *world)
{
	ECS_MODULE(world, Surfaces);
	ECS_COMPONENT_DEFINE(world, Window);
	ECS_COMPONENT_DEFINE(world, Texture);
}
