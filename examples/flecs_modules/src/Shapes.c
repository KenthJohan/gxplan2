#include "Shapes.h"

ECS_COMPONENT_DECLARE(Canvas);
ECS_COMPONENT_DECLARE(Position2);
ECS_COMPONENT_DECLARE(Color);
ECS_COMPONENT_DECLARE(Rectangle);
ECS_COMPONENT_DECLARE(Circle);

void ShapesImport(ecs_world_t *world)
{
	ECS_MODULE(world, Shapes);
	ECS_COMPONENT_DEFINE(world, Canvas);
	ECS_COMPONENT_DEFINE(world, Position2);
	ECS_COMPONENT_DEFINE(world, Color);
	ECS_COMPONENT_DEFINE(world, Rectangle);
	ECS_COMPONENT_DEFINE(world, Circle);
}
