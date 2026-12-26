#pragma once
static SDL_GPUTexture *red, *blue;
static SDL_GPUSampler *sampler;
static const uint32_t  fragment_code[] =
#include "fragment_spv.h"
;

static vrx_pipeline_handle_t make_pipeline(vrx_renderer_t *r, bool native, const uint32_t *code, size_t size, vrx_layout_t layout)
{
	vrx_pipeline_handle_t h;
	if (native) {
		VkVertexInputAttributeDescription attr = {.format = VK_FORMAT_R32G32_SFLOAT};
		assert(vrx_vulkan_pipeline(r, &(vrx_vulkan_pipeline_desc_t){.vertex = code, .vertex_bytes = size, .fragment = fragment_code, .fragment_bytes = sizeof(fragment_code), .stride = 8, .attributes = &attr, .attribute_count = 1, .samplers = 2, .instances = layout}, &h));
		return h;
	}
	SDL_GPUDevice *d  = vrx_sdlgpu_device(r);
	SDL_GPUShader *vs = SDL_CreateGPUShader(d, &(SDL_GPUShaderCreateInfo){
	                                           .code = (const Uint8 *)(code), .code_size = size, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = layout.id ? 2 : 0, .num_uniform_buffers = 1});
	SDL_GPUShader *fs = SDL_CreateGPUShader(d, &(SDL_GPUShaderCreateInfo){
	                                           .code = (const Uint8 *)fragment_code, .code_size = sizeof(fragment_code), .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT, .num_samplers = 2});
	assert(vs && fs);
	SDL_GPUVertexBufferDescription buffer = {.pitch = 8};
	SDL_GPUVertexAttribute         attr   = {.format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2};
	SDL_GPUColorTargetDescription  color  = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};

	assert(vrx_sdlgpu_pipeline(r, &(SDL_GPUGraphicsPipelineCreateInfo){.vertex_shader = vs, .fragment_shader = fs, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = &attr, .num_vertex_attributes = 1}, .target_info = {.color_target_descriptions = &color, .num_color_targets = 1}}, layout, &h));
	SDL_ReleaseGPUShader(d, vs);
	SDL_ReleaseGPUShader(d, fs);
	return h;
}

static SDL_GPUTexture *solid(SDL_GPUDevice *d, SDL_FColor color)
{
	SDL_GPUTexture       *texture = SDL_CreateGPUTexture(d, &(SDL_GPUTextureCreateInfo){
	                                                        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = 1, .height = 1, .layer_count_or_depth = 1, .num_levels = 1});
	SDL_GPUCommandBuffer *cmd     = SDL_AcquireGPUCommandBuffer(d);
	assert(texture && cmd);
	SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &(SDL_GPUColorTargetInfo){.texture = texture, .clear_color = color, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE}, 1, NULL);
	assert(pass);
	SDL_EndGPURenderPass(pass);
	assert(SDL_SubmitGPUCommandBuffer(cmd));
	return texture;
}

static vrx_material_handle_t material(vrx_renderer_t *r, bool native, bool alternate, const vrx_texture_handle_t colors[2])
{
	vrx_material_handle_t h;
	vrx_texture_view_t    views[] = {{colors[0], 0, 1, 0, 1, VRX_ASPECT_COLOR}, {colors[alternate], 0, 1, 0, 1, VRX_ASPECT_COLOR}};
	if (native) {
		vrx_vulkan_pair_t pairs[] = {{images.red.view, images.sampler}, {alternate ? images.blue.view : images.red.view, images.sampler}};
		assert(vrx_vulkan_material(r, &(vrx_vulkan_material_t){pairs, 2, views}, &h));
	} else {
		SDL_GPUTextureSamplerBinding pairs[] = {{red, sampler}, {alternate ? blue : red, sampler}};
		assert(vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){pairs, 2, views}, &h));
	}
	vrx_material_views_t copied;
	assert(vrx_renderer_material_views(r, h, &copied) && copied.count == 2 && copied.views != views);
	assert(copied.views[0].texture.id == colors[0].id && copied.views[1].texture.id == colors[alternate].id);
	return h;
}
