#pragma once
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>

enum { SIDE   = 64,
	BYTES     = SIDE * SIDE * 4,
	MAX_DRAWS = 100000 };
#include "vulkan_images.h"

static test_images_t images;
#include "readback.h"
#include "compiler/plan.h"

static SDL_GPUDevice         *device;
static SDL_GPUTexture        *target;
static SDL_GPUTransferBuffer *download;
static SDL_Window            *window;
static vrx_renderer_t        *r;
static vrx_compute_handle_t   compute;
static vrx_pipeline_handle_t  indexed, array;
static vrx_material_handle_t  materials[2];
static vrx_buffer_handle_t    vertices, indices, generated;

static const uint32_t indexed_code[] =
#include "indexed_spv.h"
;
static const uint32_t array_code[] =
#include "array_spv.h"
;
static const uint32_t fragment_code[] =
#include "fragment_spv.h"
;
static const uint32_t compute_code[] =
#include "buffer_spv.h"
;

static vrx_pipeline_handle_t pipeline(bool is_array)
{
	const uint32_t       *code  = is_array ? array_code : indexed_code;
	size_t                bytes = is_array ? sizeof(array_code) : sizeof(indexed_code);
	vrx_pipeline_handle_t h;
	if (!device) {
		VkVertexInputAttributeDescription attr = {.format = VK_FORMAT_R32G32_SFLOAT};
		assert(vrx_vulkan_pipeline(r, &(vrx_vulkan_pipeline_desc_t){.vertex = code, .vertex_bytes = bytes, .fragment = fragment_code, .fragment_bytes = sizeof(fragment_code), .stride = 8, .attributes = &attr, .attribute_count = 1, .instances = is_array ? (vrx_layout_t){0} : (vrx_layout_t){1, 64, 64}}, &h));
		return h;
	}
	SDL_GPUShader *vs = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
	                                                .code = (const Uint8 *)code, .code_size = bytes, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = is_array ? 0 : 2, .num_uniform_buffers = 1});
	SDL_GPUShader *fs = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
	                                                .code = (const Uint8 *)fragment_code, .code_size = sizeof(fragment_code), .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT});
	assert(vs && fs);
	SDL_GPUVertexBufferDescription buffer = {.pitch = 8};
	SDL_GPUVertexAttribute         attr   = {.format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2};
	SDL_GPUColorTargetDescription  color  = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};
	assert(vrx_sdlgpu_pipeline(r, &(SDL_GPUGraphicsPipelineCreateInfo){.vertex_shader = vs, .fragment_shader = fs, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = &attr, .num_vertex_attributes = 1}, .target_info = {.color_target_descriptions = &color, .num_color_targets = 1}}, is_array ? (vrx_layout_t){0} : (vrx_layout_t){1, 64, 64}, &h));
	SDL_ReleaseGPUShader(device, vs);
	SDL_ReleaseGPUShader(device, fs);
	return h;
}

static void drain(void)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(images.context.gpu.device) == VK_SUCCESS);
}

/* No hidden window or renderer setup in a frame measurement. */
static void open_device(bool native, bool audit, vrx_compile_mode_t mode, const float *points)
{
	vrx_renderer_desc_t desc = {.mode = mode, .limits = {5 << 20, 1 << 18, 1 << 18, 4 << 20, MAX_DRAWS + 256}, .encoders = {1, MAX_DRAWS, MAX_DRAWS * 136}};
	if (native) {
		r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.context.target.extent = {SIDE, SIDE}, .debug = audit, .renderer = desc});
		assert(r);
		test_images_init(&images, *vrx_vulkan_context(r));
	} else {
		assert(SDL_Init(SDL_INIT_VIDEO));
		window = SDL_CreateWindow("VRX graph", SIDE, SIDE, SDL_WINDOW_HIDDEN);
		device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, audit, "vulkan");
		assert(window && device && SDL_ClaimWindowForGPUDevice(device, window));
		target   = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
		                                        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = SIDE, .height = SIDE, .layer_count_or_depth = 1, .num_levels = 1});
		download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){
		                                               .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
		assert(target && download);
		r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .device = device, .offscreen_target = target, .renderer = desc});
		assert(r);
	}
	indexed = pipeline(false);
	array   = pipeline(true);
	for (unsigned i = 0; i < 2; ++i) {
		if (native)
			assert(vrx_vulkan_material(r, &(vrx_vulkan_material_t){0}, materials + i));
		else
			assert(vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){0}, materials + i));
	}
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){compute_code, sizeof(compute_code), 1, 1}, &compute));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){24, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, points, &vertices));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){8, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, (uint16_t[]){0, 1, 2, 0}, &indices));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){BYTES, VRX_BUFFER_COMPUTE | VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, NULL, &generated));
}

static void close_device(void)
{
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(r));
	if (device) {
		SDL_ReleaseGPUTransferBuffer(device, download);
		SDL_ReleaseGPUTexture(device, target);
		SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
		SDL_DestroyWindow(window);
		SDL_Quit();
	}
}
