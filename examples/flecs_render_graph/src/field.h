#pragma once
#include <flecs.h>

enum { POPULATION_STEP = 16,
	MAX_ASTEROIDS      = 512 };

#define FIELD_ASPECT 1.6f

typedef struct {
	float x, y;
} Vec2;

typedef struct {
	ecs_world_t *world;
	ecs_query_t *query;
	ecs_entity_t entities[MAX_ASTEROIDS];
	uint32_t     count;
} Field;

bool field_init(Field *field);
void field_resize(Field *field, uint32_t count);
void field_extract(const Field *field, Vec2 scale, float (*models)[16], Vec2 *velocities);
