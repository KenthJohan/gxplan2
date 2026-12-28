#pragma once

#include <flecs.h>

// Each root carries (Scene, root) so descendants can bind it with Scene(up, $scene).
extern ECS_TAG_DECLARE(Scene);

void ScenesImport(ecs_world_t *world);
