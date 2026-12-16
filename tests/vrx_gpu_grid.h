#pragma once

#include <vrx.h>
#include "../vendor/vrx/src/backend/sdlgpu/internal.h"
#include "../apps/demo1/src/pipelines.h"
#include "vrx_upload_times.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH  = 800,
	HEIGHT    = 600,
	PIXELS    = WIDTH * HEIGHT,
	MATERIALS = 256,
	MAX_INPUT = 100000,
	WARMUP    = 3,
#ifdef VRX_BENCH_AUDIT
	SAMPLES = 1,
#else
	SAMPLES = 101,
#endif
	CHECKS = 2 };
typedef enum { IDENTICAL,
	UNIQUE,
	MATERIAL,
	MIXED,
	PHASES } scene_t;
static const char *names[] = {"identical", "unique", "materials", "mixed", "phases"};
typedef struct {
	unsigned cols, rows;
} grid_t;
#define CHECK(expr)                                                                                \
	do {                                                                                           \
		if (!(expr)) {                                                                             \
			fprintf(stderr, "%s:%d: %s failed (%s)\n", __FILE__, __LINE__, #expr, SDL_GetError()); \
			exit(1);                                                                               \
		}                                                                                          \
	} while (0)

static SDL_GPUGraphicsPipeline *pipeline(SDL_GPUDevice *device, SDL_Window *window)
{
	static const uint32_t fragment_code[] =
#include "scaling_spv.h"
	;
	SDL_GPUShaderCreateInfo info = {
	.code_size = sizeof(triangle_vert), .code = (const Uint8 *)triangle_vert, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = 2, .num_uniform_buffers = 1};
	SDL_GPUShader *vs = SDL_CreateGPUShader(device, &info);
	CHECK(vs);
	info = (SDL_GPUShaderCreateInfo){
	.code_size = sizeof(fragment_code), .code = (const Uint8 *)fragment_code, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT, .num_samplers = 1};
	SDL_GPUShader *fs = SDL_CreateGPUShader(device, &info);
	CHECK(fs);
	SDL_GPUGraphicsPipeline *p = create_triangle_pipeline(device, window, vs, fs);
	CHECK(p);
	SDL_ReleaseGPUShader(device, fs);
	SDL_ReleaseGPUShader(device, vs);
	return p;
}

/* The green channel identifies the bound texture even on BGRA targets. */
static void create_materials(SDL_GPUDevice *device, SDL_GPUTextureSamplerBinding *pairs, vrx_sdlgpu_material_t *materials)
{
	SDL_GPUSampler        *sampler = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){0});
	SDL_GPUTransferBuffer *src     = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){
	                                                                     .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 4 * MATERIALS});
	CHECK(sampler && src);
	uint32_t *pixels = SDL_MapGPUTransferBuffer(device, src, false);
	CHECK(pixels);
	for (unsigned j = 0; j < MATERIALS; j++)
		pixels[j] = 0xff000000u | (j << 8);
	SDL_UnmapGPUTransferBuffer(device, src);
	for (unsigned j = 0; j < MATERIALS; j++) {
		SDL_GPUTexture *tex = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
		                                                   .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = 1, .height = 1, .layer_count_or_depth = 1, .num_levels = 1});
		CHECK(tex);
		pairs[j]     = (SDL_GPUTextureSamplerBinding){tex, sampler};
		materials[j] = (vrx_sdlgpu_material_t){pairs + j, 1};
	}
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	for (unsigned j = 0; j < MATERIALS; j++)
		SDL_UploadToGPUTexture(pass, &(SDL_GPUTextureTransferInfo){.transfer_buffer = src, .offset = 4 * j},
		&(SDL_GPUTextureRegion){.texture = pairs[j].texture, .w = 1, .h = 1, .d = 1}, false);
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	SDL_ReleaseGPUTransferBuffer(device, src);
}

static unsigned material_id(scene_t scene, unsigned j)
{
	return scene == MATERIAL || scene == MIXED ? (j * 2654435761u) >> 24 : 0;
}

static unsigned mesh_id(scene_t scene, unsigned j)
{
	return scene == UNIQUE || (scene == MIXED && j % 10 == 9) ? j : 0;
}

/* Place every triangle over a distinct pixel center, even at 100k. */
static unsigned center(unsigned pos, unsigned cells, unsigned extent)
{
	return (2 * pos + 1) * extent / (2 * cells);
}

static uint32_t shade(unsigned mesh)
{
	return 1 + mesh % 255;
}

static void fill_grid(grid_t grid, const vrx_gring_slice_t *v, const vrx_gring_slice_t *i, const vrx_gring_slice_t *m)
{
	unsigned n = grid.cols * grid.rows;
	for (unsigned j = 0; j < n; j++) {
		float    c          = shade(j) / 255.f;
		vertex_t triangle[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
		unsigned x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
		float    matrix[16] = {[0] = 1.f / grid.cols, [5] = 1.f / grid.rows, [10] = 1, [15] = 1, [12] = (2.f * x + 1) / WIDTH - 1, [13] = 1 - (2.f * y + 1) / HEIGHT};
		memcpy((vertex_t *)v->cpu_ptr + 3 * j, triangle, sizeof(triangle));
		memcpy((uint16_t *)i->cpu_ptr + 3 * j, (uint16_t[]){0, 1, 2}, 6);
		memcpy((float *)m->cpu_ptr + 16 * j, matrix, sizeof(matrix));
	}
}

#ifdef VRX_BENCH_REPLAY
static bool sweep;
#endif
static void record(vrx_encoder_t encoder, scene_t scene, unsigned n, vrx_buffer_slice_t v, vrx_buffer_slice_t i, vrx_buffer_slice_t m)
{
	for (unsigned j = 0; j < n; j++) {
		unsigned           mesh = mesh_id(scene, j);
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v.buffer, v.byte_offset + mesh * 60, 60}, .indices = {i.buffer, i.byte_offset + mesh * 6, 6}, .vertex_stride = sizeof(vertex_t), .index_format = VRX_INDEX_U16, .count = 3},
		.transforms     = {m.buffer, m.byte_offset + j * 64, 64},
		.instance_count = 1,
		.flags          = VRX_GCMD_INDEXED_BATCHABLE};
		vrx_draw_t meta = {.sequence = j, .phase = scene == PHASES ? j % 4 : 0, .material = material_id(scene, j)};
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

static void verify(SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download,
scene_t scene, grid_t grid, bool reference)
{
	static uint32_t       expected[PIXELS];
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = target, .w = WIDTH, .h = HEIGHT, .d = 1},
	&(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const uint32_t *pixels = SDL_MapGPUTransferBuffer(device, download, false);
	CHECK(pixels);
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
