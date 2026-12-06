#pragma once
#include <flecs.h>

typedef struct
{
	int32_t id;
} Window;

typedef struct
{
	int32_t id;
} Pass;

typedef struct
{
	int dummy;
} DrawTriangle;

extern ECS_COMPONENT_DECLARE(Window);
extern ECS_COMPONENT_DECLARE(DrawTriangle);

void VrxImport(ecs_world_t *world);
