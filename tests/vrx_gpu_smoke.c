#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "../apps/demo1/src/triangle_vert.h"
#include "../apps/demo1/src/triangle_frag.h"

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
		.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
		.width = 32, .height = 16, .layer_count_or_depth = 1,
		.num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1
	};
	SDL_GPUTexture *color_texture = SDL_CreateGPUTexture(device, &color_info);
	assert(color_texture);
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
	vrx_sdlgpu_t backend;
	assert(vrx_sdlgpu_init(&backend, device, NULL, 256));
	vrx_sdlgpu_pipeline_t pipeline_metadata = {
		.pipeline = pipeline, .color_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		.depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, .vertex_buffers = 1, .vertex_uniforms = 1
	};
	backend.graphics_pipelines = &pipeline_metadata;
	backend.graphics_pipeline_count = 1;
	vrx_texture_desc_t color_desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET};
	vrx_texture_desc_t depth_desc = {32, 16, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_DEPTH_TARGET};
	vrx_texture_handle_t color, depth;
	assert(vrx_sdlgpu_texture_import(&backend, color_texture, &color_desc, &color));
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
	assert(vrx_commands_init(&commands, 20, 2 * sizeof(float[16])));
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
	assert(vrx_commands_begin_render(&commands, &pass));
	assert(vrx_commands_bind_pipeline(&commands, 0));
	assert(vrx_commands_bind_vertex(&commands, 0, vertex_buffer, 0));
	assert(vrx_commands_bind_index(&commands, index_buffer, 0, sizeof(uint16_t)));
	assert(vrx_commands_uniform(&commands, VRX_STAGE_VERTEX, 0, near_model, sizeof(near_model)));
	assert(vrx_commands_draw_indexed(&commands, 3, 1, 0, 0, 0));
	assert(vrx_commands_end_render(&commands));
	pass.color_load = VRX_LOAD;
	pass.depth_load = VRX_LOAD;
	assert(vrx_commands_begin_render(&commands, &pass));
	assert(vrx_commands_bind_pipeline(&commands, 0));
	assert(vrx_commands_bind_vertex(&commands, 0, vertex_buffer, 3 * sizeof(vertex_t)));
	assert(vrx_commands_bind_index(&commands, index_buffer, 0, sizeof(uint16_t)));
	assert(vrx_commands_uniform(&commands, VRX_STAGE_VERTEX, 0, far_model, sizeof(far_model)));
	assert(vrx_commands_draw_indexed(&commands, 3, 1, 0, 0, 0));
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
	SDL_GPUTextureRegion source = {.texture = color_texture, .w = 32, .h = 16, .d = 1};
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
	SDL_ReleaseGPUTexture(device, color_texture);
	SDL_DestroyGPUDevice(device);
	SDL_Quit();
	return 0;
}
