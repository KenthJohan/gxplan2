#pragma once
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include "vrx_gpu_pipeline.h"
#include <string.h>

#include "grid.h"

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
		materials[j] = (vrx_sdlgpu_material_t){pairs + j, 1, NULL};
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
