#pragma once

#include <flecs.h>

// (DrawWith, shape component) selects a technique on a profile.
typedef struct {
	ecs_entity_t technique;
} DrawWith;

extern ECS_COMPONENT_DECLARE(DrawWith);

// (RenderProfile, profile) sets a camera default or a shape hierarchy override.
// A shape uses its own profile, then the nearest ancestor's, then the camera's.
extern ECS_TAG_DECLARE(RenderProfile);

void RenderingImport(ecs_world_t *world);
