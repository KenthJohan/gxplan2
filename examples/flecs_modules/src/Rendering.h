#pragma once

#include <flecs.h>

// (DrawWith, shape component) selects a technique on a profile.
typedef struct {
	ecs_entity_t technique;
} DrawWith;

extern ECS_COMPONENT_DECLARE(DrawWith);

// (RenderProfile, profile) selects one profile on a camera.
extern ECS_TAG_DECLARE(RenderProfile);

void RenderingImport(ecs_world_t *world);
