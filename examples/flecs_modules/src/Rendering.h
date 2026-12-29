#pragma once

#include <flecs.h>

// (DrawWith, shape component) selects a technique for one shape type.
// A shape uses its own mapping, then the nearest ChildOf ancestor's,
// then the camera's mapping. Cameras inherit defaults through IsA.
typedef struct {
	ecs_entity_t technique;
} DrawWith;

extern ECS_COMPONENT_DECLARE(DrawWith);

void RenderingImport(ecs_world_t *world);
