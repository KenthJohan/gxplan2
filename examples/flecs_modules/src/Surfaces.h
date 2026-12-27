#pragma once

#include <flecs.h>
#include <stdint.h>

typedef struct {
	uint32_t width, height; // Requested size in window coordinates.
} Window;

typedef struct {
	uint32_t width, height; // Image size in texels.
} Texture;

typedef struct {
	float x, y; // Top-left corner in destination coordinates.
	float width, height;
} Viewport;

typedef struct {
	float zoom;     // Destination units per world unit.
	float rotation; // Radians about the camera's Position2.
} Camera2;

extern ECS_COMPONENT_DECLARE(Window);
extern ECS_COMPONENT_DECLARE(Texture);
extern ECS_COMPONENT_DECLARE(Viewport);
extern ECS_COMPONENT_DECLARE(Camera2);

void SurfacesImport(ecs_world_t *world);
