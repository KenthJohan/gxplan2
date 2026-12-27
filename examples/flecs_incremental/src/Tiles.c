#include "Tiles.h"

ECS_COMPONENT_DECLARE(Tile);
ECS_COMPONENT_DECLARE(Color);
ECS_TAG_DECLARE(Tilted);

void TilesImport(ecs_world_t *world)
{
	ECS_MODULE(world, Tiles);
	ECS_COMPONENT_DEFINE(world, Tile);
	ECS_COMPONENT_DEFINE(world, Color);
	ECS_TAG_DEFINE(world, Tilted);
}
