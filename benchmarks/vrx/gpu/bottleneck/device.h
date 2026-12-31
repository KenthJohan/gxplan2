#pragma once
#include "vulkan_images.h"
static test_images_t images;
#include "readback.h"

static SDL_GPUDevice         *device;
static SDL_GPUTransferBuffer *download;
static SDL_Window            *window;
static SDL_GPUTexture        *target;

static const uint32_t vertex[] =
#include "view.h"
;
static const uint32_t light[] =
#include "light.h"
;
static const uint32_t heavy[] =
#include "heavy.h"
;
static const uint32_t shadows[] =
#include "shadows.h"
;
static const uint32_t lighting[] =
#include "lighting.h"
;
static const uint32_t filter[] =
#include "filter.h"
;
static const uint32_t expand[] =
#include "expand.h"
;
static const uint32_t classify[] =
#include "classify.h"
;
static const uint32_t scatter[] =
#include "scatter.h"
;
static const uint32_t scan[] =
#include "scan.h"
;
static const uint32_t prefix_code[] =
#include "prefix.h"
;

static void create_device(Scene *s, bool native, bool audit, bool expensive)
{
	const uint32_t     *fragment = expensive ? heavy : light;
	size_t              bytes    = expensive ? sizeof heavy : sizeof light;
	vrx_renderer_desc_t config   = {.limits = {262144, 65536, 65536, 131072, 128}, .encoders = {1, 128, 1024 * 1024}};
	// Only the six exported graph images receive draws.
	if (native) {
		s->r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.context.target.extent = {64, 64}, .debug = audit, .renderer = config});
		assert(s->r);
		if (audit)
			test_images_init(&images, *vrx_vulkan_context(s->r));
		VkVertexInputAttributeDescription attr = {.format = VK_FORMAT_R32G32B32A32_SFLOAT};
		assert(vrx_vulkan_pipeline(s->r, &(vrx_vulkan_pipeline_desc_t){.vertex = vertex, .vertex_bytes = sizeof vertex, .fragment = fragment, .fragment_bytes = bytes, .stride = 16, .attributes = &attr, .attribute_count = 1, .instances = layout}, &s->pipeline));
		assert(vrx_vulkan_material(s->r, &(vrx_vulkan_material_t){0}, &s->paint));
	} else {
		assert(SDL_Init(SDL_INIT_VIDEO));
		window = SDL_CreateWindow("Bottleneck", 64, 64, SDL_WINDOW_HIDDEN);
		device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, audit, "vulkan");
		assert(window && device && SDL_ClaimWindowForGPUDevice(device, window));
		target = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = 64, .height = 64, .layer_count_or_depth = 1, .num_levels = 1});
		assert(target);
		if (audit) {
			download = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
			assert(download);
		}
		s->r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .device = device, .offscreen_target = target, .renderer = config});
		assert(s->r);
		SDL_GPUShader *vs = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){.code = (const Uint8 *)vertex, .code_size = sizeof vertex, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = 2, .num_uniform_buffers = 1});
		SDL_GPUShader *fs = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){.code = (const Uint8 *)fragment, .code_size = bytes, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT});
		assert(vs && fs);
		SDL_GPUVertexBufferDescription buffer = {.pitch = 16};
		SDL_GPUVertexAttribute         attr   = {.format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4};
		SDL_GPUColorTargetDescription  color  = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};
		assert(vrx_sdlgpu_pipeline(s->r, &(SDL_GPUGraphicsPipelineCreateInfo){.vertex_shader = vs, .fragment_shader = fs, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = &attr, .num_vertex_attributes = 1}, .target_info = {.color_target_descriptions = &color, .num_color_targets = 1}}, layout, &s->pipeline));
		SDL_ReleaseGPUShader(device, vs);
		SDL_ReleaseGPUShader(device, fs);
		assert(vrx_sdlgpu_material(s->r, &(vrx_sdlgpu_material_t){0}, &s->paint));
	}
	vrx_renderer_t *r = s->r;
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){shadows, sizeof shadows, 1, 1}, &s->depth));
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){lighting, sizeof lighting, 3, 1}, &s->shade));
	if (s->post)
		assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){filter, sizeof filter, 1, 1}, &s->blur));
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){expand, sizeof expand, 1, 1}, &s->expand));
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){classify, sizeof classify, 2, 1}, &s->classify));
	if (s->hierarchical) {
		assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){scan, sizeof scan, 0, 1}, &s->scan));
		assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){prefix_code, sizeof prefix_code, 1, 3}, &s->scatter));
	} else
		assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){scatter, sizeof scatter, 1, 3}, &s->scatter));
}

static Pixel albedo[CELLS];

static void create_buffers(Scene *s)
{
	vrx_renderer_t *r = s->r;
	float           corners[VIEWS][3][4];
	for (unsigned i = 0; i < VIEWS; ++i)
		for (unsigned j = 0; j < 3; ++j) {
			float *v = corners[i][j];
			v[0]     = 2 * (i % 2) + (j == 1);
			v[1]     = j == 2;
			v[2]     = 8 * (i / 2);
			v[3]     = 4 * (i / 2);
		}
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){sizeof corners, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, corners, &s->vertices));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){8, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, (uint16_t[]){0, 1, 2, 0}, &s->indices));
	uint32_t generations[COUNT];
	for (unsigned i = 0; i < COUNT; i++)
		generations[i] = 1;
	for (unsigned i = 0; i < CELLS; i++)
		albedo[i] = (Pixel){{32 + (i * 37) % 201, 32 + (i * 19) % 211, 32 + (i * 7) % 197, 0}};
	assert(vrx_renderer_table(r, &(vrx_table_desc_t){material_layout, CELLS, generations}, albedo, &s->materials));
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++) {
		assert(vrx_renderer_table(r, &(vrx_table_desc_t){layout, COUNT, generations}, NULL, &s->buffers[i][TABLE]));
		for (unsigned b = FIRST_BUFFER; b <= LAST_BUFFER; b++) {
			if (b == TABLE || b == CAMERA || (b == FILTER && !s->post))
				continue;
			unsigned           bytes = sizes[b] * (b >= MASK ? s->producers : 1);
			vrx_buffer_usage_t usage = VRX_BUFFER_COMPUTE;
			if (b == COMMAND)
				usage |= VRX_BUFFER_INDIRECT;
			if (b == RECORDS)
				usage |= VRX_BUFFER_STORAGE;
			assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){bytes, usage, VRX_MEMORY_GPU, NULL}, NULL, &s->buffers[i][b]));
		}
	}
}

static void drain(const Scene *s)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(vrx_vulkan_context(s->r)->gpu.device) == VK_SUCCESS);
}

static void close_device(Scene *s, bool audit)
{
	vrx_plan_release(s->plan);
	if (!device && audit)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(s->r));
	if (device) {
		if (audit)
			SDL_ReleaseGPUTransferBuffer(device, download);
		SDL_ReleaseGPUTexture(device, target);
		SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
		SDL_DestroyWindow(window);
		SDL_Quit();
	}
}
