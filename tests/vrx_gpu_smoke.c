#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "../apps/demo1/src/triangle_vert.h"
#include "../apps/demo1/src/triangle_frag.h"
#include "../apps/demo1/src/fullscreen_vert.h"
#include "../apps/demo1/src/fullscreen_frag.h"

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

int main(void)
{
	assert(SDL_Init(SDL_INIT_VIDEO));
	SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	assert(device);
	SDL_GPUTextureCreateInfo color_info = {
		.type = SDL_GPU_TEXTURETYPE_2D,
		.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
		.width = 32, .height = 16, .layer_count_or_depth = 1,
		.num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1
	};
	SDL_GPUTexture *color_texture = SDL_CreateGPUTexture(device, &color_info);
	assert(color_texture);
	color_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
	SDL_GPUTexture *output_texture = SDL_CreateGPUTexture(device, &color_info);
	assert(output_texture);
	SDL_GPUShaderCreateInfo shader_info = {
		.code_size = sizeof(triangle_vert), .code = (const Uint8 *)triangle_vert,
		.entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV,
		.stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_uniform_buffers = 1
	};
	SDL_GPUShader *vertex_shader = SDL_CreateGPUShader(device, &shader_info);
	assert(vertex_shader);
	shader_info.code_size = sizeof(triangle_frag);
	shader_info.code = (const Uint8 *)triangle_frag;
	shader_info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader_info.num_uniform_buffers = 0;
	SDL_GPUShader *fragment_shader = SDL_CreateGPUShader(device, &shader_info);
	assert(fragment_shader);
	SDL_GPUVertexBufferDescription vertex_layout = {
		.slot = 0, .pitch = sizeof(vertex_t), .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX
	};
	SDL_GPUVertexAttribute attributes[] = {
		{.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = offsetof(vertex_t, position)},
		{.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = offsetof(vertex_t, color)}
	};
	SDL_GPUColorTargetDescription color_target = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};
	SDL_GPUGraphicsPipelineCreateInfo pipeline_info = {
		.vertex_shader = vertex_shader, .fragment_shader = fragment_shader,
		.vertex_input_state = {
			.vertex_buffer_descriptions = &vertex_layout, .num_vertex_buffers = 1,
			.vertex_attributes = attributes, .num_vertex_attributes = 2
		},
		.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
		.depth_stencil_state = {
			.compare_op = SDL_GPU_COMPAREOP_LESS, .enable_depth_test = true, .enable_depth_write = true
		},
		.target_info = {
			.color_target_descriptions = &color_target, .num_color_targets = 1,
			.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, .has_depth_stencil_target = true
		}
	};
	SDL_GPUGraphicsPipeline *pipeline = SDL_CreateGPUGraphicsPipeline(device, &pipeline_info);
	assert(pipeline);
	SDL_ReleaseGPUShader(device, vertex_shader);
	SDL_ReleaseGPUShader(device, fragment_shader);
	shader_info = (SDL_GPUShaderCreateInfo){
		.code_size = sizeof(fullscreen_vert), .code = (const Uint8 *)fullscreen_vert,
		.entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX
	};
	vertex_shader = SDL_CreateGPUShader(device, &shader_info);
	assert(vertex_shader);
	shader_info.code_size = sizeof(fullscreen_frag);
	shader_info.code = (const Uint8 *)fullscreen_frag;
	shader_info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader_info.num_samplers = 1;
	fragment_shader = SDL_CreateGPUShader(device, &shader_info);
	assert(fragment_shader);
	pipeline_info.vertex_shader = vertex_shader;
	pipeline_info.fragment_shader = fragment_shader;
	pipeline_info.vertex_input_state = (SDL_GPUVertexInputState){0};
	pipeline_info.depth_stencil_state = (SDL_GPUDepthStencilState){0};
	pipeline_info.target_info.has_depth_stencil_target = false;
	SDL_GPUGraphicsPipeline *sample_pipeline = SDL_CreateGPUGraphicsPipeline(device, &pipeline_info);
	assert(sample_pipeline);
	SDL_ReleaseGPUShader(device, vertex_shader);
	SDL_ReleaseGPUShader(device, fragment_shader);
	SDL_GPUSamplerCreateInfo sampler_info = {
		.min_filter = SDL_GPU_FILTER_NEAREST, .mag_filter = SDL_GPU_FILTER_NEAREST
	};
	SDL_GPUSampler *sampler = SDL_CreateGPUSampler(device, &sampler_info);
	assert(sampler);
	vrx_sdlgpu_t backend;
	assert(vrx_sdlgpu_init(&backend, device, 256));
	vrx_sdlgpu_pipeline_t pipeline_metadata[] = {
		{.pipeline = pipeline, .color_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		 .depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT},
		{.pipeline = sample_pipeline, .color_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		 .depth_format = SDL_GPU_TEXTUREFORMAT_INVALID}
	};
	vrx_pipeline_requirements_t requirements[] = {
		{.vertex_buffers = 1, .vertex_uniforms = 1}, {.fragment_samplers = 1}
	};
	backend.graphics_pipelines = pipeline_metadata;
	backend.graphics_requirements = requirements;
	backend.graphics_pipeline_count = SDL_arraysize(pipeline_metadata);
	backend.samplers = &sampler;
	backend.sampler_count = 1;
	vrx_texture_desc_t color_desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET | VRX_TEXTURE_SAMPLED};
	vrx_texture_desc_t output_desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET};
	vrx_texture_desc_t depth_desc = {32, 16, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_DEPTH_TARGET};
	vrx_texture_handle_t color, depth, output;
	assert(vrx_sdlgpu_texture_import(&backend, color_texture, &color_desc, &color));
	assert(vrx_sdlgpu_texture_import(&backend, output_texture, &output_desc, &output));
	assert(vrx_sdlgpu_texture_create(&backend, &depth_desc, &depth));
	const vertex_t vertices[] = {
		{{-0.8f, -0.8f}, {0, 1, 0}}, {{0.8f, -0.8f}, {0, 1, 0}}, {{0, 0.8f}, {0, 1, 0}},
		{{-0.8f, -0.8f}, {0, 0, 1}}, {{0.8f, -0.8f}, {0, 0, 1}}, {{0, 0.8f}, {0, 0, 1}}
	};
	const uint16_t indices[] = {0, 1, 2, 0};
	vrx_buffer_desc_t vertex_desc = {sizeof(vertices), VRX_BUFFER_VERTEX};
	vrx_buffer_desc_t index_desc = {sizeof(indices), VRX_BUFFER_INDEX};
	vrx_buffer_handle_t vertex_buffer, index_buffer;
	assert(vrx_sdlgpu_buffer_create(&backend, &vertex_desc, &vertex_buffer));
	assert(vrx_sdlgpu_buffer_create(&backend, &index_desc, &index_buffer));
	assert(vrx_sdlgpu_begin(&backend));
	vrx_gring_slice_t vertex_slice, index_slice;
	assert(vrx_gring_alloc(&backend.ring, sizeof(vertices), 4, &vertex_slice));
	assert(vrx_gring_alloc(&backend.ring, sizeof(indices), 4, &index_slice));
	memcpy(vertex_slice.cpu_ptr, vertices, sizeof(vertices));
	memcpy(index_slice.cpu_ptr, indices, sizeof(indices));
	vrx_commands_t commands;
	assert(vrx_commands_init(&commands, 24, 2 * sizeof(float[16])));
	assert(vrx_commands_reset(&commands, &backend.ring));
	assert(vrx_commands_upload(&commands, vertex_buffer, 0, vertex_slice.byte_offset, sizeof(vertices)));
	assert(vrx_commands_upload(&commands, index_buffer, 0, index_slice.byte_offset, sizeof(indices)));
	vrx_render_pass_desc_t pass = {
		.color = color, .depth = depth, .color_load = VRX_CLEAR, .color_store = VRX_STORE,
		.clear_color = {1, 0, 0, 1}, .depth_load = VRX_CLEAR, .depth_store = VRX_STORE,
		.clear_depth = 1
	};
	const float near_model[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	const float far_model[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0.5f, 1};
	vrx_t2_producer_t producer;
	vrx_t2_collector_t collector;
	assert(vrx_t2_producer_init(&producer, 2, 12, 2 * sizeof(near_model)));
	assert(vrx_t2_producer_reset(&producer, &backend.ring));
	assert(vrx_t2_collector_init(&collector, 2));
	vrx_t2_vertex_t vertex = {0, vertex_buffer, 3 * sizeof(vertex_t)};
	vrx_t2_uniform_t uniform = {VRX_STAGE_VERTEX, 0, far_model, sizeof(far_model)};
	vrx_t2_draw_t draw = {
		.pass = 1, .key = 1, .pipeline = 0, .vertices = &vertex, .vertex_count = 1,
		.uniforms = &uniform, .uniform_count = 1, .indexed = true, .index_buffer = index_buffer,
		.index_size = sizeof(uint16_t), .count = 3, .instances = 1
	};
	assert(vrx_t2_producer_draw(&producer, &draw));
	vertex.offset = 0;
	uniform.data = near_model;
	draw.pass = 0;
	assert(vrx_t2_producer_draw(&producer, &draw));
	const uint32_t pass_ids[] = {0, 1};
	vrx_t2_producer_t *producers[] = {&producer};
	assert(vrx_commands_begin_render(&commands, &pass));
	assert(vrx_t2_emit_pass(&collector, &commands, 0, pass_ids, 2, producers, 1, requirements, 2));
	assert(vrx_commands_end_render(&commands));
	pass.color_load = VRX_LOAD;
	pass.depth_load = VRX_LOAD;
	assert(vrx_commands_begin_render(&commands, &pass));
	assert(vrx_t2_emit_pass(&collector, &commands, 1, pass_ids, 2, producers, 1, requirements, 2));
	assert(vrx_commands_end_render(&commands));
	vrx_t2_collector_fini(&collector);
	vrx_t2_producer_fini(&producer);
	vrx_render_pass_desc_t sample_pass = {
		.color = output, .color_load = VRX_CLEAR, .color_store = VRX_STORE,
		.clear_color = {0, 0, 1, 1}
	};
	assert(vrx_commands_begin_render(&commands, &sample_pass));
	assert(vrx_commands_bind_pipeline(&commands, 1));
	assert(vrx_commands_bind_sampler(&commands, VRX_STAGE_FRAGMENT, 0, color, 0));
	assert(vrx_commands_draw(&commands, 3, 1, 0, 0));
	assert(vrx_commands_end_render(&commands));
	assert(vrx_sdlgpu_submit_commands(&backend, &commands));
	assert(SDL_WaitForGPUIdle(device));

	SDL_GPUTransferBufferCreateInfo transfer_info = {
		.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 64 * 16 * 4
	};
	SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
	assert(transfer);
	SDL_GPUCommandBuffer *download = SDL_AcquireGPUCommandBuffer(device);
	assert(download);
	SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(download);
	assert(copy);
	SDL_GPUTextureRegion source = {.texture = output_texture, .w = 32, .h = 16, .d = 1};
	SDL_GPUTextureTransferInfo destination = {.transfer_buffer = transfer, .pixels_per_row = 64, .rows_per_layer = 16};
	SDL_DownloadFromGPUTexture(copy, &source, &destination);
	SDL_EndGPUCopyPass(copy);
	SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(download);
	assert(fence && SDL_WaitForGPUFences(device, true, &fence, 1));
	const uint8_t *pixels = SDL_MapGPUTransferBuffer(device, transfer, false);
	assert(pixels);
	const uint8_t *corner = pixels;
	const uint8_t *center = pixels + (8 * 64 + 16) * 4;
	assert(corner[0] == 255 && corner[1] == 0 && corner[2] == 0 && corner[3] == 255);
	assert(center[0] == 0 && center[1] == 255 && center[2] == 0 && center[3] == 255);
	SDL_UnmapGPUTransferBuffer(device, transfer);
	SDL_ReleaseGPUFence(device, fence);
	SDL_ReleaseGPUTransferBuffer(device, transfer);
	vrx_commands_fini(&commands);
	vrx_sdlgpu_fini(&backend);
	SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
	SDL_ReleaseGPUGraphicsPipeline(device, sample_pipeline);
	SDL_ReleaseGPUSampler(device, sampler);
	SDL_ReleaseGPUTexture(device, color_texture);
	SDL_ReleaseGPUTexture(device, output_texture);
	SDL_DestroyGPUDevice(device);
	SDL_Quit();
	return 0;
}
