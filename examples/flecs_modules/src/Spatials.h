#pragma once

#include <flecs.h>

typedef struct {
	float x, y; // Relative to the parent, in world units.
} Position2;

typedef struct {
	float matrix[9]; // Column-major 2D transform, computed in EcsPostUpdate.
} WorldTransform3;

extern ECS_COMPONENT_DECLARE(Position2);
extern ECS_COMPONENT_DECLARE(WorldTransform3);

void SpatialsImport(ecs_world_t *world);
