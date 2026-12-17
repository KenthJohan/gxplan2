#pragma once
#include <vrx.h>
#include "vrx_gpu_pipeline.h"
#include <string.h>

enum { WIDTH  = 800,
	HEIGHT    = 600,
	PIXELS    = WIDTH * HEIGHT,
	MATERIALS = 256 };
typedef struct {
	unsigned cols, rows;
} grid_t;
/* The green channel identifies the bound texture even on BGRA targets. */
static inline void create_materials(SDL_GPUDevice *device, SDL_GPUTextureSamplerBinding *pairs, vrx_sdlgpu_material_t *materials)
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

static inline const uint32_t *read_pixels(SDL_GPUDevice *device, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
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
	return pixels;
}
