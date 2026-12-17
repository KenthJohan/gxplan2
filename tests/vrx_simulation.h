#pragma once
typedef struct {
	float x, y, z;
} Position, Velocity;
typedef struct {
	float m[16];
} Transform;

static inline void advance_orbit(Position *p, Velocity *v, Transform *t, int count)
{
	for (int i = 0; i < count; i++) {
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
