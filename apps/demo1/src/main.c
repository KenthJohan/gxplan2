#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

static bool create_pipelines(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUGraphicsPipeline **pipelines)
{
	SDL_GPUShader          *vertex = NULL, *particles = NULL, *fragment = NULL;
	bool                    result = false;
	SDL_GPUShaderCreateInfo shader = {
	.code_size           = sizeof(triangle_vert),
	.code                = (const Uint8 *)triangle_vert,
	.entrypoint          = "main",
	.format              = SDL_GPU_SHADERFORMAT_SPIRV,
	.stage               = SDL_GPU_SHADERSTAGE_VERTEX,
	.num_storage_buffers = 0,
	.num_uniform_buffers = 1,
	};
	vertex = SDL_CreateGPUShader(device, &shader);
	if (!vertex)
		goto cleanup;
	shader.code_size           = sizeof(particles_vert);
	shader.code                = (const Uint8 *)particles_vert;
	shader.num_storage_buffers = 0;
	particles                  = SDL_CreateGPUShader(device, &shader);
	if (!particles)
		goto cleanup;
	shader.code_size           = sizeof(triangle_frag);
	shader.code                = (const Uint8 *)triangle_frag;
	shader.stage               = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader.num_uniform_buffers = 0;
	fragment                   = SDL_CreateGPUShader(device, &shader);
	if (!fragment)
		goto cleanup;
	SDL_GPUVertexBufferDescription vertex_buffer = {
	.slot       = 0,
	.pitch      = sizeof(vertex_t),
	.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
	};
	SDL_GPUVertexAttribute attributes[] = {
	{.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = offsetof(vertex_t, position)},
	{.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = offsetof(vertex_t, color)},
	};
	SDL_GPUColorTargetDescription     color = {.format = SDL_GetGPUSwapchainTextureFormat(device, window)};
	SDL_GPUGraphicsPipelineCreateInfo info  = {
	 .vertex_shader      = vertex,
	 .fragment_shader    = fragment,
	 .vertex_input_state = {.vertex_buffer_descriptions = &vertex_buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = 2},
	 .primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	 .target_info        = {.color_target_descriptions = &color, .num_color_targets = 1},
    };
	pipelines[0] = SDL_CreateGPUGraphicsPipeline(device, &info);
	if (!pipelines[0])
		goto cleanup;
	info.vertex_shader = particles;
	pipelines[1]       = SDL_CreateGPUGraphicsPipeline(device, &info);
	result             = pipelines[1] != NULL;
cleanup:
	if (vertex)
		SDL_ReleaseGPUShader(device, vertex);
	if (particles)
		SDL_ReleaseGPUShader(device, particles);
	if (fragment)
		SDL_ReleaseGPUShader(device, fragment);
	return result;
}

static bool submit_draws(vrx_commands_t *commands, vrx_sdlgpu_t *backend,
vrx_buffer_handle_t vertex_buffer, vrx_buffer_handle_t index_buffer)
{
	const vertex_t vertices[] = {
	{{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}},
	{{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}},
	{{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}},
	};
	const uint16_t         indices[] = {0, 1, 2, 0};
	vrx_gring_allocator_t *ring      = &backend->ring;
	vrx_gring_slice_t      vertex, index;
	if (!vrx_gring_alloc(ring, sizeof(vertices), alignof(vertex_t), &vertex) ||
	    !vrx_gring_alloc(ring, sizeof(indices), 4, &index))
		return SDL_SetError("VRX ring allocation failed");
	memcpy(vertex.cpu_ptr, vertices, sizeof(vertices));
	memcpy(index.cpu_ptr, indices, sizeof(indices));
	const float            model_matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	vrx_render_pass_desc_t pass             = {
	            .swapchain   = true,
	            .color_load  = VRX_CLEAR,
	            .color_store = VRX_STORE,
	            .clear_color = {0.05f, 0.06f, 0.09f, 1.0f},
    };
	if (!vrx_commands_reset(commands, ring) ||
	    !vrx_commands_upload(commands, vertex_buffer, 0, vertex.byte_offset, sizeof(vertices)) ||
	    !vrx_commands_upload(commands, index_buffer, 0, index.byte_offset, sizeof(indices)) ||
	    !vrx_commands_begin_render(commands, &pass) ||
	    !vrx_commands_bind_pipeline(commands, 0) ||
	    !vrx_commands_bind_vertex(commands, 0, vertex_buffer, 0) ||
	    !vrx_commands_bind_index(commands, index_buffer, 0, sizeof(uint16_t)) ||
	    !vrx_commands_uniform(commands, VRX_STAGE_VERTEX, 0, model_matrix, sizeof(model_matrix)) ||
	    !vrx_commands_draw_indexed(commands, 3, 1, 0, 0, 0) ||
	    !vrx_commands_end_render(commands))
		return SDL_SetError("VRX command recording failed");
	pass.color_load = VRX_LOAD;
	if (!vrx_commands_begin_render(commands, &pass) ||
	    !vrx_commands_bind_pipeline(commands, 1) ||
	    !vrx_commands_bind_vertex(commands, 0, vertex_buffer, 0) ||
	    !vrx_commands_uniform(commands, VRX_STAGE_VERTEX, 0, model_matrix, sizeof(model_matrix)) ||
	    !vrx_commands_draw(commands, 3, 32, 0, 0) ||
	    !vrx_commands_end_render(commands))
		return SDL_SetError("VRX command recording failed");
	return true;
}

int main(int argc, char **argv)
{
	int                      frame_limit   = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	int                      result        = 1;
	uint64_t                 frames        = 0;
	SDL_Window              *window        = NULL;
	SDL_GPUDevice           *device        = NULL;
	SDL_GPUGraphicsPipeline *pipelines[2]  = {NULL};
	vrx_sdlgpu_t             backend       = {0};
	vrx_commands_t           commands      = {0};
	vrx_buffer_handle_t      vertex_buffer = {0}, index_buffer = {0};
	bool                     claimed = false;
	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", 800, 600, SDL_WINDOW_RESIZABLE);
	if (!window)
		goto cleanup;
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	if (!device || !SDL_ClaimWindowForGPUDevice(device, window))
		goto cleanup;
	claimed = true;
	if (!create_pipelines(device, window, pipelines) ||
	    !vrx_sdlgpu_init(&backend, device, window, 4096))
		goto cleanup;
	vrx_sdlgpu_pipeline_t pipeline_info[] = {
	{.pipeline = pipelines[0], .color_format = SDL_GetGPUSwapchainTextureFormat(device, window), .depth_format = SDL_GPU_TEXTUREFORMAT_INVALID, .vertex_buffers = 1, .vertex_uniforms = 1},
	{.pipeline = pipelines[1], .color_format = SDL_GetGPUSwapchainTextureFormat(device, window), .depth_format = SDL_GPU_TEXTUREFORMAT_INVALID, .vertex_buffers = 1, .vertex_uniforms = 1}};
	backend.graphics_pipelines      = pipeline_info;
	backend.graphics_pipeline_count = SDL_arraysize(pipeline_info);
	vrx_buffer_desc_t vertex_desc   = {3 * sizeof(vertex_t), VRX_BUFFER_VERTEX};
	vrx_buffer_desc_t index_desc    = {4 * sizeof(uint16_t), VRX_BUFFER_INDEX};
	if (!vrx_sdlgpu_buffer_create(&backend, &vertex_desc, &vertex_buffer) ||
	    !vrx_sdlgpu_buffer_create(&backend, &index_desc, &index_buffer))
		goto cleanup;
	if (!vrx_commands_init(&commands, 32, 2 * sizeof(float[16]))) {
		SDL_SetError("VRX command list initialization failed");
		goto cleanup;
	}
	bool running = true;
	while (running) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		}
		if (!running)
			break;

		if (!vrx_sdlgpu_begin(&backend))
			goto cleanup;

		if (!submit_draws(&commands, &backend, vertex_buffer, index_buffer))
			goto cleanup;
		if (!vrx_sdlgpu_submit_commands(&backend, &commands))
			goto cleanup;

		++frames;
		if (frame_limit > 0 && frames >= (uint64_t)frame_limit)
			break;
	}
	result = 0;
cleanup:
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	vrx_commands_fini(&commands);
	if (device) {
		if (!SDL_WaitForGPUIdle(device)) {
			fprintf(stderr, "VRX demo could not wait for GPU idle: %s\n", SDL_GetError());
			result = 1;
		}
		vrx_sdlgpu_fini(&backend);
		for (size_t i = 0; i < SDL_arraysize(pipelines); ++i)
			if (pipelines[i])
				SDL_ReleaseGPUGraphicsPipeline(device, pipelines[i]);
		if (claimed)
			SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
