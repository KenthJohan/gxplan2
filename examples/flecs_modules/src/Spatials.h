#pragma once

#include <flecs.h>

typedef struct {
	float x, y; // Relative to the nearest ancestor with WorldTransform3.
} Position2;

// Add alongside Position2 to compute and pass on a world transform.
typedef struct {
	float matrix[9]; // Column-major 2D transform, computed in EcsPostUpdate.
} WorldTransform3;

extern ECS_COMPONENT_DECLARE(Position2);
extern ECS_COMPONENT_DECLARE(WorldTransform3);

void SpatialsImport(ecs_world_t *world);
