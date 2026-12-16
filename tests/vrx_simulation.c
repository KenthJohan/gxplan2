/* A separate, continuously progressing Flecs workload. The parent closes
 * stdin to finish the current tick and check the world before shutdown. */
#include <flecs.h>
#include <assert.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { ENTITIES = 100000,
	THREADS     = 8,
	WARMUP      = 100 };
typedef struct {
	float x, y, z;
} Position, Velocity;
typedef struct {
	float m[16];
} Transform;

static void integrate(ecs_iter_t *it)
{
	Position  *p = ecs_field(it, Position, 0);
	Velocity  *v = ecs_field(it, Velocity, 1);
	Transform *t = ecs_field(it, Transform, 2);
	for (int i = 0; i < it->count; i++) {
		/* Accelerate toward the origin with an exactly periodic orbit. */
		v[i].x += p[i].x > 0 ? -1 : 1;
		v[i].y += p[i].y > 0 ? -2 : 2;
		v[i].z += p[i].z > 0 ? -3 : 3;
		p[i].x += v[i].x;
		p[i].y += v[i].y;
		p[i].z += v[i].z;
		t[i] = (Transform){{[0] = 1, [5] = 1, [10] = 1, [12] = p[i].x, [13] = p[i].y, [14] = p[i].z, [15] = 1}};
	}
}

static uint64_t now(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_MONOTONIC, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	FILE *samples = fopen(argv[1], "w");
	assert(samples);
	ecs_world_t *world = ecs_init();
	ECS_COMPONENT(world, Position);
	ECS_COMPONENT(world, Velocity);
	ECS_COMPONENT(world, Transform);
	ECS_SYSTEM(world, integrate, EcsOnUpdate, Position, Velocity, Transform);
	ecs_system_update(world, integrate, &(ecs_system_desc_t){.multi_threaded = true});
	static ecs_entity_t ids[ENTITIES];
	for (int i = 0; i < ENTITIES; i++) {
		ecs_entity_t e = ids[i] = ecs_new(world);
		int          speed      = i % 64;
		ecs_set(world, e, Position, {0, 0, 0});
		ecs_set(world, e, Velocity, {speed, 2 * speed, 3 * speed});
		ecs_add(world, e, Transform);
	}
	ecs_set_threads(world, THREADS);
	for (int i = 0; i < WARMUP; i++)
		assert(ecs_progress(world, 1.f / 60));
	fprintf(samples, "sample,start_ns,tick_ns\n");
	puts("ready");
	fflush(stdout);
	unsigned      tick    = 0;
	struct pollfd control = {.fd = 0, .events = POLLIN};
	for (;;) {
		uint64_t start = now();
		assert(ecs_progress(world, 1.f / 60));
		fprintf(samples, "%u,%" PRIu64 ",%" PRIu64 "\n", tick++, start, now() - start);
		int rc = poll(&control, 1, 0);
		assert(rc >= 0);
		if (rc)
			break;
	}
	assert(!fclose(samples));
	int x[64] = {0}, speed[64];
	for (int i = 0; i < 64; i++) {
		speed[i] = i;
		for (unsigned j = 0; j < WARMUP + tick; j++) {
			speed[i] += x[i] > 0 ? -1 : 1;
			x[i] += speed[i];
		}
	}
	for (int i = 0; i < ENTITIES; i++) {
		const Position  *p      = ecs_get(world, ids[i], Position);
		const Velocity  *v      = ecs_get(world, ids[i], Velocity);
		const Transform *t      = ecs_get(world, ids[i], Transform);
		int              offset = x[i % 64], sign = speed[i % 64];
		assert(p->x == offset && p->y == 2 * offset && p->z == 3 * offset);
		assert(v->x == sign && v->y == 2 * sign && v->z == 3 * sign);
		Transform expected = {{[0] = 1, [5] = 1, [10] = 1, [12] = p->x, [13] = p->y, [14] = p->z, [15] = 1}};
		assert(!memcmp(t, &expected, sizeof(expected)));
	}
	return ecs_fini(world);
}
