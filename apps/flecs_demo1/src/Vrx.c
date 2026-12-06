#include "Vrx.h"

#include <stdlib.h>
#include <stdio.h>

ECS_COMPONENT_DECLARE(Window);
ECS_COMPONENT_DECLARE(DrawTriangle);

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ecs_set_name_prefix(world, "Vrx");

	ECS_COMPONENT_DEFINE(world, Window);
	ECS_COMPONENT_DEFINE(world, DrawTriangle);

	ecs_struct(world,
	{.entity = ecs_id(Window),
	.members = {
	{.name = "id", .type = ecs_id(ecs_i32_t)},
	}});

	ecs_struct(world,
	{.entity = ecs_id(DrawTriangle),
	.members = {
	{.name = "dummy", .type = ecs_id(ecs_i32_t)},
	}});
}
