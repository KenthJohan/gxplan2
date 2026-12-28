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
	float x, y;          // Top-left corner in destination coordinates.
	float width, height; // Positive dimensions in destination units.
} Viewport;

typedef struct {
	Viewport viewport;
	float    zoom;     // Positive destination units per world unit.
	float    rotation; // Clockwise radians about the camera's Position2.

	// Computed in EcsPostUpdate. Only use the matrix when has_projection is true.
	bool  has_projection;
	float view_projection[9]; // Column-major world to normalized device coordinates.
} Camera2;

extern ECS_COMPONENT_DECLARE(Window);
extern ECS_COMPONENT_DECLARE(Texture);
extern ECS_COMPONENT_DECLARE(Camera2);

// A camera can select one scene with (Views, scene).
extern ECS_TAG_DECLARE(Views);

void SurfacesImport(ecs_world_t *world);
