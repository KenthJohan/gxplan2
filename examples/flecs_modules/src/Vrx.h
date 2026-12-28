#pragma once

#include <flecs.h>

extern ECS_TAG_DECLARE(VrxFailed);

extern ecs_entity_t QuadRectangle;
extern ecs_entity_t SdfRectangle;
extern ecs_entity_t SdfCircle;

void VrxImport(ecs_world_t *world);
