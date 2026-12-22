#pragma once
#include <flecs.h>

enum { POPULATION_STEP = 16,
	MAX_ASTEROIDS      = 512 };

#define FIELD_ASPECT 1.6f

typedef struct {
	float x, y;
} Vec2;

// World center and size * (cos(angle), sin(angle)), one std430 vec4.
typedef struct {
	Vec2 position, axis;
} Asteroid;

_Static_assert(sizeof(Asteroid) == 16, "Match asteroids.vert and arrows.comp");

typedef struct {
	ecs_world_t *world;
	ecs_query_t *query;
	ecs_entity_t entities[MAX_ASTEROIDS];
	uint32_t     count;
} Field;

bool field_init(Field *field);
void field_resize(Field *field, uint32_t count);
void field_extract(const Field *field, Asteroid *bodies, Vec2 *velocities);
