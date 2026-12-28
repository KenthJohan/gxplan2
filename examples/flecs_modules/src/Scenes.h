#pragma once

#include <flecs.h>

// A shape belongs to its nearest ancestor tagged Scene.
extern ECS_TAG_DECLARE(Scene);

void ScenesImport(ecs_world_t *world);
