#pragma once

#include <flecs.h>

extern ECS_TAG_DECLARE(VrxFailed);

void VrxImport(ecs_world_t *world);
