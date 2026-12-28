#pragma once

#include <flecs.h>

extern ECS_TAG_DECLARE(VrxFailed);

extern ecs_entity_t QuadRectangle;
extern ecs_entity_t SdfRectangle;
extern ecs_entity_t SdfCircle;

bool vrx_validate_profile(const ecs_world_t *world, ecs_entity_t profile);

void VrxImport(ecs_world_t *world);
