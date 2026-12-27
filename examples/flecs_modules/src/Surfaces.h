#pragma once

#include <flecs.h>
#include <stdint.h>

typedef struct {
	uint32_t width, height; // Requested size in window coordinates.
} Window;

typedef struct {
	uint32_t width, height; // Image size in texels.
} Texture;

extern ECS_COMPONENT_DECLARE(Window);
extern ECS_COMPONENT_DECLARE(Texture);

void SurfacesImport(ecs_world_t *world);
