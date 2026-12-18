#pragma once
#include <vrx.h>
#include "../../../support/rendering/vertex.h"
#include <string.h>

enum { WIDTH  = 800,
	HEIGHT    = 600,
	PIXELS    = WIDTH * HEIGHT,
	MATERIALS = 256 };
typedef struct {
	unsigned cols, rows;
} grid_t;
/* Place every triangle over a distinct pixel center, even at 100k. */
static unsigned center(unsigned pos, unsigned cells, unsigned extent)
{
	return (2 * pos + 1) * extent / (2 * cells);
}

static uint32_t shade(unsigned mesh)
{
	return 1 + mesh % 255;
}

static inline void grid_matrix(float *out, grid_t grid, unsigned cell, float depth)
{
	unsigned x = center(cell % grid.cols, grid.cols, WIDTH), y = center(cell / grid.cols, grid.rows, HEIGHT);
	float    matrix[16] = {[0] = 1.f / grid.cols, [5] = 1.f / grid.rows, [10] = 1, [15] = 1, [14] = depth, [12] = (2.f * x + 1) / WIDTH - 1, [13] = 1 - (2.f * y + 1) / HEIGHT};
	memcpy(out, matrix, sizeof(matrix));
}

static inline void fill_grid(grid_t grid, const vrx_gring_slice_t *v, const vrx_gring_slice_t *i, const vrx_gring_slice_t *m)
{
	unsigned n = grid.cols * grid.rows;
	for (unsigned j = 0; j < n; j++) {
		float    c          = shade(j) / 255.f;
		vertex_t triangle[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
		memcpy((vertex_t *)v->cpu_ptr + 3 * j, triangle, sizeof(triangle));
		memcpy((uint16_t *)i->cpu_ptr + 3 * j, (uint16_t[]){0, 1, 2}, 6);
		grid_matrix((float *)m->cpu_ptr + 16 * j, grid, j, 0);
	}
}
