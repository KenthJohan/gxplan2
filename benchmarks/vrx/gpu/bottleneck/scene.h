#pragma once
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
	COLS    = 128,
	ROWS    = 64,
	CELLS   = COLS * ROWS,
	COUNT   = 2 * CELLS,
	BLOCKS  = COUNT / 128,
	VIEWS   = 6,
	CAMERAS = 3,
	PERIOD  = 11,
	WARM    = 2 * PERIOD,
	SAMPLES = 12 * PERIOD,
	BYTES   = 3840 * 2160 * 4,
	SIDE    = 3840
};
typedef struct {
	uint32_t v[4];
} Pixel;
typedef struct {
	float m[16];
} Candidate;
typedef struct {
	float plane[6][4], draw[4];
} Frustum;

enum { VERTICES = 1,
	INDICES,
	ALBEDO,
	HEIGHTS,
	SHADOW,
	LIGHT,
	FILTER,
	TABLE,
	CAMERA = 9,
	MASK,
	COMMAND,
	FLAG,
	RECORDS,
	SCANNED,
	TARGET = 50 };
enum { DEPTH = 1,
	SHADE,
	BLUR,
	EXPAND,
	CLASSIFY = 10,
	SCAN     = 15,
	SCATTER  = 20,
	DRAW     = 30 };
enum { FIRST_BUFFER = SHADOW,
	LAST_BUFFER     = RECORDS };
static const vrx_layout_t layout          = {1, sizeof(Candidate), 64};
static const vrx_layout_t material_layout = {2, sizeof(Pixel), 16};
static const unsigned     sizes[]         = {
[SHADOW]  = CELLS * 8,
[LIGHT]   = CELLS * 16,
[FILTER]  = CELLS * 16,
[TABLE]   = COUNT * 64,
[MASK]    = (2 + BLOCKS + COUNT) * 4,
[COMMAND] = 20,
[FLAG]    = 4,
[RECORDS] = COUNT * 16};
typedef struct {
	unsigned              width, height, readers, producers, views;
	bool                  post, cpu, hierarchical;
	vrx_execution_plan_t *plan;
	vrx_renderer_t       *r;
	vrx_pipeline_handle_t pipeline;
	vrx_material_handle_t paint;
	vrx_compute_handle_t  depth, shade, blur, expand, classify, scan, scatter;
	vrx_buffer_handle_t   vertices, indices, materials;
	vrx_buffer_handle_t   buffers[VRX_FRAMES_IN_FLIGHT][LAST_BUFFER + 1];
} Scene;

typedef struct {
	unsigned             step, slot, input, commands;
	vrx_output_t         images[VIEWS];
	uint64_t             start, prepare, begin, wait, record, compile, hash, submit, wall;
	vrx_renderer_stats_t stats;
} Frame;

static unsigned           version(unsigned field, unsigned producer) { return field + 10 * producer; }
static unsigned           extent(unsigned pixels, unsigned view) { return view ? pixels / 2 : pixels; }
static vrx_buffer_slice_t slice(const Scene *s, unsigned slot, unsigned field, unsigned producer)
{
	return (vrx_buffer_slice_t){s->buffers[slot][field], producer * sizes[field], sizes[field]};
}
