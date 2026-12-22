#pragma once

#include <vrx.h>
#include "../../../vendor/vrx/src/backend/sdlgpu/internal.h"
#include "../../support/gpu/vrx_gpu_assets.h"
#include "vrx_upload_times.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_INPUT = 100000,
	WARMUP       = 3,
#ifdef VRX_BENCH_AUDIT
	SAMPLES = 1,
#elif defined(VRX_BENCH_MEMORY)
	SAMPLES = 11,
#else
	SAMPLES = 101,
#endif
	CHECKS = 2 };
typedef enum { IDENTICAL,
	UNIQUE,
	MATERIAL,
	MIXED,
	PHASES } scene_t;
static const char              *names[] = {"identical", "unique", "materials", "mixed", "phases"};
static SDL_GPUGraphicsPipeline *pipeline(SDL_GPUDevice *device, SDL_Window *window)
{
	static const uint32_t fragment_code[] =
#include "scaling_spv.h"
	;
	return grid_pipeline(device, window, fragment_code, sizeof(fragment_code), 1);
}

static unsigned material_id(scene_t scene, unsigned j)
{
	return scene == MATERIAL || scene == MIXED ? (j * 2654435761u) >> 24 : 0;
}

static unsigned mesh_id(scene_t scene, unsigned j)
{
	return scene == UNIQUE || (scene == MIXED && j % 10 == 9) ? j : 0;
}

static vrx_gcmd_indexed_t grid_draw(unsigned j, unsigned mesh, vrx_buffer_slice_t v, vrx_buffer_slice_t i, vrx_gring_slice_t m)
{
	return (vrx_gcmd_indexed_t){
	.geometry       = {.vertices = {v.buffer, v.byte_offset + mesh * 60, 60}, .indices = {i.buffer, i.byte_offset + mesh * 6, 6}, .vertex_stride = sizeof(vertex_t), .index_format = VRX_INDEX_U16, .count = 3},
	.instances      = {m.destination.buffer, m.destination.byte_offset + j * 64, 64},
	.instance_owner = m.instance_owner,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE};
}

#ifdef VRX_BENCH_REPLAY
static bool sweep;
#endif
static void record(vrx_encoder_t encoder, scene_t scene, unsigned n, vrx_buffer_slice_t v, vrx_buffer_slice_t i, const vrx_gring_slice_t *matrices, unsigned per)
{
	CHECK(per && n % per == 0);
	for (unsigned first = 0; first < n; first += per, ++matrices) {
		for (unsigned j = first; j < first + per; j++) {
			unsigned           mesh = mesh_id(scene, j);
			vrx_gcmd_indexed_t draw = grid_draw(j - first, mesh, v, i, *matrices);
			vrx_draw_t         meta = {.sequence = j, .phase = scene == PHASES ? j % 4 : 0, .material = material_id(scene, j)};
#ifdef VRX_BENCH_REPLAY
			if (sweep) {
				draw.flags = 0;
				if (replay_state == PIPELINE_STATE)
					meta.pipeline = j % 2;
			}
#endif
			CHECK(vrx_encoder_indexed(encoder, meta, &draw));
		}
	}
}

static void verify(SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
scene_t scene, grid_t grid, bool reference)
{
	static uint32_t expected[PIXELS];
	const uint32_t *pixels = read_pixels(device, target, download);
	for (unsigned j = 0; j < grid.cols * grid.rows; j++) {
		unsigned x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
		uint32_t color = 0xff000000u | (material_id(scene, j) << 8) | (shade(mesh_id(scene, j)) * 0x10001u);
		if (pixels[y * WIDTH + x] != color) {
			fprintf(stderr, "%s input %u at %u,%u expected %08x got %08x\n", names[scene], j, x, y, color, pixels[y * WIDTH + x]);
			exit(1);
		}
	}
	if (reference)
		memcpy(expected, pixels, sizeof(expected));
	else
		CHECK(!memcmp(expected, pixels, sizeof(expected)));
	SDL_UnmapGPUTransferBuffer(device, download);
}
