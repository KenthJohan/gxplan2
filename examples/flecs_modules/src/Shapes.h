#pragma once

#include <flecs.h>

typedef struct {
	float width, height;
} Canvas;

typedef struct {
	float x, y;
} Position2;

typedef struct {
	float r, g, b, a; // Each channel ranges from 0 to 1.
} Color;

typedef struct {
	float width, height;
} Rectangle;

typedef struct {
	float radius;
} Circle;

extern ECS_COMPONENT_DECLARE(Canvas);
extern ECS_COMPONENT_DECLARE(Position2);
extern ECS_COMPONENT_DECLARE(Color);
extern ECS_COMPONENT_DECLARE(Rectangle);
extern ECS_COMPONENT_DECLARE(Circle);

void ShapesImport(ecs_world_t *world);
