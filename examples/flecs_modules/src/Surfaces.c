#include "Surfaces.h"

ECS_COMPONENT_DECLARE(Window);
ECS_COMPONENT_DECLARE(Texture);
ECS_COMPONENT_DECLARE(Viewport);
ECS_COMPONENT_DECLARE(Camera2);

void SurfacesImport(ecs_world_t *world)
{
	ECS_MODULE(world, Surfaces);
	ECS_COMPONENT_DEFINE(world, Window);
	ECS_COMPONENT_DEFINE(world, Texture);
	ECS_COMPONENT_DEFINE(world, Viewport);
	ECS_COMPONENT_DEFINE(world, Camera2);
}
