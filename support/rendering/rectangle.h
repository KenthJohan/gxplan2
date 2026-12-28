#pragma once

#include <vrx/vrx_sdlgpu.h>
#include "pipelines.h"
#include "rectangle_vert.h"
#include "rectangle_frag.h"
#include "rounded_rectangle_frag.h"
#include "circle_frag.h"

typedef struct {
	const uint32_t *code;
	size_t          bytes;
} rectangle_fragment_t;

static const rectangle_fragment_t solid_rectangle_shader   = {rectangle_frag, sizeof(rectangle_frag)};
static const rectangle_fragment_t rounded_rectangle_shader = {rounded_rectangle_frag, sizeof(rounded_rectangle_frag)};
static const rectangle_fragment_t circle_shader            = {circle_frag, sizeof(circle_frag)};

typedef struct {
	float scale[2];
	float offset[2];
} rectangle_viewport_t;

// Matches Rectangle in shaders/rectangle.vert.
typedef struct {
	float                basis[4];
	float                center[2];
	float                size[2];
	float                color[4];
	rectangle_viewport_t viewport;
} rectangle_instance_t;

_Static_assert(sizeof(rectangle_instance_t) == 64, "Rectangle shader stride");
static const vrx_layout_t rectangle_layout = {2, sizeof(rectangle_instance_t), 64};

static inline bool rectangle_mesh(vrx_renderer_t *renderer, vrx_geometry_t *out)
{
	const float vertices[][2] = {
	{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
	const uint16_t indices[] = {0, 1, 2, 0, 2, 3};
	*out                     = (vrx_geometry_t){.vertices.byte_size = sizeof(vertices), .indices.byte_size = sizeof(indices), .vertex_stride = sizeof(vertices[0]), .index_format = VRX_INDEX_U16, .count = 6};
	return vrx_renderer_buffer(renderer, &(vrx_buffer_desc_t){sizeof(vertices), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "Rectangle vertices"}, vertices, &out->vertices.buffer) &&
	       vrx_renderer_buffer(renderer, &(vrx_buffer_desc_t){sizeof(indices), VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "Rectangle indices"}, indices, &out->indices.buffer);
}

static inline bool rectangle_pipeline(vrx_renderer_t *renderer, SDL_Window *window, rectangle_fragment_t fragment_shader, vrx_pipeline_handle_t *out)
{
	SDL_GPUDevice        *device = vrx_sdlgpu_device(renderer);
	const vertex_shader_t shader = {rectangle_vert, sizeof(rectangle_vert), rectangle_layout, false};
	SDL_GPUShader        *vertex = triangle_vertex_shader(device, &shader);
	if (!vertex)
		return false;
	SDL_GPUShader *fragment = triangle_fragment_shader(device, fragment_shader.code, fragment_shader.bytes, 0);
	if (!fragment) {
		SDL_ReleaseGPUShader(device, vertex);
		return false;
	}

	const SDL_GPUVertexBufferDescription buffer   = {.pitch = sizeof(float[2]), .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX};
	const SDL_GPUVertexAttribute         position = {.format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2};
	const SDL_GPUColorTargetDescription  color    = {
	    .format      = SDL_GetGPUSwapchainTextureFormat(device, window),
	    .blend_state = {.enable_blend = true,
	    .src_color_blendfactor        = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
	    .dst_color_blendfactor        = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
	    .color_blend_op               = SDL_GPU_BLENDOP_ADD,
	    .src_alpha_blendfactor        = SDL_GPU_BLENDFACTOR_ONE,
	    .dst_alpha_blendfactor        = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
	    .alpha_blend_op               = SDL_GPU_BLENDOP_ADD}};
	const SDL_GPUGraphicsPipelineCreateInfo info = {
	.vertex_shader      = vertex,
	.fragment_shader    = fragment,
	.vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = &position, .num_vertex_attributes = 1},
	.primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	.target_info        = {.color_target_descriptions = &color, .num_color_targets = 1}};
	bool ok = vrx_sdlgpu_pipeline(renderer, &info, rectangle_layout, out);
	SDL_ReleaseGPUShader(device, fragment);
	SDL_ReleaseGPUShader(device, vertex);
	return ok;
}
