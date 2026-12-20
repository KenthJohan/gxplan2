#include "field.h"
#include <math.h>
#include <string.h>

typedef Vec2 Position;
typedef Vec2 Velocity;
typedef struct {
	float radius, phase, speed, size;
} Orbit;

static ECS_COMPONENT_DECLARE(Position);
static ECS_COMPONENT_DECLARE(Velocity);
static ECS_COMPONENT_DECLARE(Orbit);

// Evaluate the ellipse and its derivative at the same instant, including
// when adding new entities while the simulation is paused.
static void sample(const Orbit *orbit, Position *position, Velocity *velocity)
{
	float x   = orbit->radius * cosf(orbit->phase);
	float y   = orbit->radius * sinf(orbit->phase);
	*position = (Position){FIELD_ASPECT * x, y};
	*velocity = (Velocity){-FIELD_ASPECT * y * orbit->speed, x * orbit->speed};
}

static void Advance(ecs_iter_t *it)
{
	Orbit    *orbits     = ecs_field(it, Orbit, 0);
	Position *positions  = ecs_field(it, Position, 1);
	Velocity *velocities = ecs_field(it, Velocity, 2);
	for (int i = 0; i < it->count; i++) {
		orbits[i].phase = fmodf(orbits[i].phase + orbits[i].speed * it->delta_time, 6.2831853f);
		sample(&orbits[i], &positions[i], &velocities[i]);
	}
}

bool field_init(Field *field)
{
	ecs_world_t *world = field->world = ecs_init();
	ECS_COMPONENT_DEFINE(world, Orbit);
	ECS_COMPONENT_DEFINE(world, Position);
	ECS_COMPONENT_DEFINE(world, Velocity);

	const ecs_system_desc_t advance = {
	.phase       = EcsOnUpdate,
	.callback    = Advance,
	.query.terms = {
	{.id = ecs_id(Orbit), .inout = EcsInOut},
	{.id = ecs_id(Position), .inout = EcsOut},
	{.id = ecs_id(Velocity), .inout = EcsOut},
	},
	};
	if (!ecs_system_init(world, &advance))
		return false;

	const ecs_query_desc_t extract = {.terms = {
	                                  {.id = ecs_id(Orbit), .inout = EcsIn},
	                                  {.id = ecs_id(Position), .inout = EcsIn},
	                                  {.id = ecs_id(Velocity), .inout = EcsIn},
	                                  }};
	field->query                   = ecs_query_init(world, &extract);
	return field->query != NULL;
}

void field_resize(Field *field, uint32_t count)
{
	while (field->count > count)
		ecs_delete(field->world, field->entities[--field->count]);

	while (field->count < count) {
		uint32_t i = field->count;
		// Golden-angle spacing and deterministic radii keep a paused scene reproducible.
		float radius = sqrtf(0.06f + 0.76f * fmodf(i * 0.137f, 1.0f));
		Orbit orbit  = {
		 .radius = radius,
		 .phase  = fmodf(i * 2.3999632f, 6.2831853f),
		 .speed  = 0.30f / (radius * sqrtf(radius)),
		 .size   = 0.020f + 0.028f * fmodf(i * 0.7320508f, 1.0f),
        };
		Position position;
		Velocity velocity;
		sample(&orbit, &position, &velocity);
		ecs_entity_t entity = ecs_new(field->world);
		ecs_set_ptr(field->world, entity, Orbit, &orbit);
		ecs_set_ptr(field->world, entity, Position, &position);
		ecs_set_ptr(field->world, entity, Velocity, &velocity);
		field->entities[field->count++] = entity;
	}
}

void field_extract(const Field *field, Vec2 scale, float (*models)[16], Vec2 *velocities)
{
	ecs_iter_t it = ecs_query_iter(field->world, field->query);
	while (ecs_query_next(&it)) {
		const Orbit    *orbits    = ecs_field(&it, Orbit, 0);
		const Position *positions = ecs_field(&it, Position, 1);
		const Velocity *motion    = ecs_field(&it, Velocity, 2);
		for (int i = 0; i < it.count; i++) {
			float       angle = orbits[i].phase * 2;
			float       c = orbits[i].size * cosf(angle), s = orbits[i].size * sinf(angle);
			const float model[16] = {
			scale.x * c, scale.y * s, 0, 0,
			-scale.x * s, scale.y * c, 0, 0,
			0, 0, 1, 0,
			scale.x * positions[i].x, scale.y * positions[i].y, 0, 1};
			memcpy(*models++, model, sizeof(model));
			*velocities++ = motion[i];
		}
	}
}
