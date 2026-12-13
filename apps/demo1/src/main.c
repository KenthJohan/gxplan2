#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"
#include "fullscreen_vert.h"
#include "fullscreen_frag.h"

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

static bool create_pipelines(SDL_GPUDevice *device, SDL_Window *const *windows, size_t window_count, SDL_GPUGraphicsPipeline **pipelines)
{
	SDL_GPUShader          *vertex = NULL, *particles = NULL, *fragment = NULL;
	SDL_GPUShader          *fullscreen = NULL, *sample = NULL;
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
	SDL_GPUColorTargetDescription     color = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};
	SDL_GPUGraphicsPipelineCreateInfo info  = {
	 .vertex_shader      = vertex,
	 .fragment_shader    = fragment,
	 .vertex_input_state = {.vertex_buffer_descriptions = &vertex_buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = 2},
	 .primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	 .target_info        = {.color_target_descriptions = &color, .num_color_targets = 1, .depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT, .has_depth_stencil_target = true},
    };
	pipelines[0] = SDL_CreateGPUGraphicsPipeline(device, &info);
	if (!pipelines[0])
		goto cleanup;
	info.vertex_shader = particles;
	pipelines[1]       = SDL_CreateGPUGraphicsPipeline(device, &info);
	if (!pipelines[1])
		goto cleanup;
	shader = (SDL_GPUShaderCreateInfo){
	.code_size = sizeof(fullscreen_vert), .code = (const Uint8 *)fullscreen_vert, .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX};
	fullscreen = SDL_CreateGPUShader(device, &shader);
	if (!fullscreen)
		goto cleanup;
	shader.code_size    = sizeof(fullscreen_frag);
	shader.code         = (const Uint8 *)fullscreen_frag;
	shader.stage        = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader.num_samplers = 1;
	sample              = SDL_CreateGPUShader(device, &shader);
	if (!sample)
		goto cleanup;
	info.vertex_shader                        = fullscreen;
	info.fragment_shader                      = sample;
	info.vertex_input_state                   = (SDL_GPUVertexInputState){0};
	info.target_info.has_depth_stencil_target = false;
	for (size_t i = 0; i < window_count; ++i) {
		color.format     = SDL_GetGPUSwapchainTextureFormat(device, windows[i]);
		pipelines[2 + i] = SDL_CreateGPUGraphicsPipeline(device, &info);
		if (!pipelines[2 + i])
			goto cleanup;
	}
	result = true;
cleanup:
	if (vertex)
		SDL_ReleaseGPUShader(device, vertex);
	if (particles)
		SDL_ReleaseGPUShader(device, particles);
	if (fragment)
		SDL_ReleaseGPUShader(device, fragment);
	if (fullscreen)
		SDL_ReleaseGPUShader(device, fullscreen);
	if (sample)
		SDL_ReleaseGPUShader(device, sample);
	return result;
}

static bool submit_draws(vrx_commands_t *commands, vrx_sdlgpu_t *backend,
vrx_buffer_handle_t vertex_buffer, vrx_buffer_handle_t index_buffer,
vrx_texture_handle_t color, vrx_texture_handle_t depth,
const vrx_swapchain_handle_t *swapchains, size_t window_count)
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
	            .color       = color,
	            .depth       = depth,
	            .color_load  = VRX_CLEAR,
	            .color_store = VRX_STORE,
	            .clear_color = {0.05f, 0.06f, 0.09f, 1.0f},
	            .depth_load  = VRX_CLEAR,
	            .depth_store = VRX_STORE,
	            .clear_depth = 1.0f,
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
	pass.depth_load = VRX_LOAD;
	if (!vrx_commands_begin_render(commands, &pass) ||
	    !vrx_commands_bind_pipeline(commands, 1) ||
	    !vrx_commands_bind_vertex(commands, 0, vertex_buffer, 0) ||
	    !vrx_commands_uniform(commands, VRX_STAGE_VERTEX, 0, model_matrix, sizeof(model_matrix)) ||
	    !vrx_commands_draw(commands, 3, 32, 0, 0) ||
	    !vrx_commands_end_render(commands))
		return SDL_SetError("VRX command recording failed");
	for (size_t i = 0; i < window_count; ++i) {
		pass = (vrx_render_pass_desc_t){
		.swapchain = swapchains[i], .color_load = VRX_CLEAR, .color_store = VRX_STORE, .clear_color = {0, 0, 0, 1}};
		if (!vrx_commands_begin_render(commands, &pass) ||
		    !vrx_commands_bind_pipeline(commands, (uint32_t)(2 + i)) ||
		    !vrx_commands_bind_sampler(commands, VRX_STAGE_FRAGMENT, 0, color, 0) ||
		    !vrx_commands_draw(commands, 3, 1, 0, 0) ||
		    !vrx_commands_end_render(commands))
			return SDL_SetError("VRX sample pass recording failed");
	}
	return true;
}

static bool resize_targets(vrx_sdlgpu_t *backend, uint32_t width, uint32_t height,
vrx_texture_handle_t *color, vrx_texture_handle_t *depth)
{
	vrx_texture_desc_t   color_desc = {width, height, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET | VRX_TEXTURE_SAMPLED};
	vrx_texture_desc_t   depth_desc = {width, height, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_DEPTH_TARGET};
	vrx_texture_handle_t new_color, new_depth;
	if (!vrx_sdlgpu_texture_create(backend, &color_desc, &new_color) ||
	    !vrx_sdlgpu_texture_create(backend, &depth_desc, &new_depth))
		return false;
	if ((color->generation && !vrx_sdlgpu_texture_destroy(backend, *color)) ||
	    (depth->generation && !vrx_sdlgpu_texture_destroy(backend, *depth)))
		return false;
	*color = new_color;
	*depth = new_depth;
	return true;
}

static bool test_resize(SDL_Window *window, int width, int height)
{
	int actual_width, actual_height;
	if (!SDL_SetWindowSize(window, width, height) || !SDL_SyncWindow(window) ||
	    !SDL_GetWindowSize(window, &actual_width, &actual_height))
		return false;
	if (actual_width != width || actual_height != height)
		return SDL_SetError("VRX test window resize did not take effect");
	return true;
}

int main(int argc, char **argv)
{
	int                      frame_limit   = 0;
	int                      result        = 1;
	uint64_t                 frames        = 0;
	SDL_Window              *windows[2]    = {NULL};
	size_t                   window_count  = 1;
	bool                     resize_test   = false;
	SDL_GPUDevice           *device        = NULL;
	SDL_GPUGraphicsPipeline *pipelines[4]  = {NULL};
	SDL_GPUSampler          *sampler       = NULL;
	vrx_sdlgpu_t             backend       = {0};
	vrx_commands_t           commands      = {0};
	vrx_buffer_handle_t      vertex_buffer = {0}, index_buffer = {0};
	vrx_texture_handle_t     color = {0}, depth = {0};
	vrx_swapchain_handle_t   swapchains[2] = {{0}};
	int                      target_width = 0, target_height = 0;
	bool                     claimed[2] = {false};
	for (int i = 1; i < argc; ++i) {
		if (!strcmp(argv[i], "--frames") && i + 1 < argc)
			frame_limit = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--two-windows"))
			window_count = 2;
		else if (!strcmp(argv[i], "--resize-test"))
			resize_test = true;
		else {
			fprintf(stderr, "Usage: %s [--frames N] [--two-windows] [--resize-test]\n", argv[0]);
			return 1;
		}
	}
	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	for (size_t i = 0; i < window_count; ++i) {
		windows[i] = SDL_CreateWindow(i ? "VRX second window" : "VRX particles", 800, 600, SDL_WINDOW_RESIZABLE);
		if (!windows[i])
			goto cleanup;
	}
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	if (!device)
		goto cleanup;
	for (size_t i = 0; i < window_count; ++i) {
		if (!SDL_ClaimWindowForGPUDevice(device, windows[i]))
			goto cleanup;
		claimed[i] = true;
	}
	if (!create_pipelines(device, windows, window_count, pipelines) ||
	    !vrx_sdlgpu_init(&backend, device, 4096))
		goto cleanup;
	for (size_t i = 0; i < window_count; ++i)
		if (!vrx_sdlgpu_swapchain_register(&backend, windows[i], &swapchains[i]))
			goto cleanup;
	SDL_GPUSamplerCreateInfo sampler_info = {.min_filter = SDL_GPU_FILTER_NEAREST, .mag_filter = SDL_GPU_FILTER_NEAREST};
	sampler                               = SDL_CreateGPUSampler(device, &sampler_info);
	if (!sampler)
		goto cleanup;
	vrx_sdlgpu_pipeline_t pipeline_info[] = {
	{.pipeline = pipelines[0], .color_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT},
	{.pipeline = pipelines[1], .color_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT},
	{.pipeline = pipelines[2], .color_format = SDL_GetGPUSwapchainTextureFormat(device, windows[0]), .depth_format = SDL_GPU_TEXTUREFORMAT_INVALID},
	{.pipeline = pipelines[3], .color_format = window_count > 1 ? SDL_GetGPUSwapchainTextureFormat(device, windows[1]) : SDL_GPU_TEXTUREFORMAT_INVALID, .depth_format = SDL_GPU_TEXTUREFORMAT_INVALID}};
	vrx_pipeline_requirements_t requirements[] = {
	{.vertex_buffers = 1, .vertex_uniforms = 1},
	{.vertex_buffers = 1, .vertex_uniforms = 1},
	{.fragment_samplers = 1},
	{.fragment_samplers = 1}};
	backend.graphics_pipelines      = pipeline_info;
	backend.graphics_requirements   = requirements;
	backend.graphics_pipeline_count = 2 + window_count;
	backend.samplers                = &sampler;
	backend.sampler_count           = 1;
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

		if (resize_test && frames == 1 && !test_resize(windows[0], 640, 480))
			goto cleanup;
		if (resize_test && frames == 2 && window_count > 1 && !test_resize(windows[1], 500, 400))
			goto cleanup;
		int width = 0, height = 0;
		for (size_t i = 0; i < window_count; ++i) {
			int candidate_width, candidate_height;
			if (!SDL_GetWindowSizeInPixels(windows[i], &candidate_width, &candidate_height))
				goto cleanup;
			if (candidate_width > 0 && candidate_height > 0 &&
			    !(SDL_GetWindowFlags(windows[i]) & SDL_WINDOW_MINIMIZED)) {
				width  = candidate_width;
				height = candidate_height;
				break;
			}
		}
		if (!width || !height) {
			if (!color.generation) {
				SDL_Delay(16);
				continue;
			}
			width  = target_width;
			height = target_height;
		}
		if (resize_test && frames == 1 && width == target_width && height == target_height) {
			SDL_SetError("VRX test target resize did not take effect");
			goto cleanup;
		}
		if ((width != target_width || height != target_height) &&
		    !resize_targets(&backend, (uint32_t)width, (uint32_t)height, &color, &depth))
			goto cleanup;
		target_width  = width;
		target_height = height;
		if (!vrx_sdlgpu_begin(&backend))
			goto cleanup;

		if (!submit_draws(&commands, &backend, vertex_buffer, index_buffer, color, depth, swapchains, window_count))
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
		if (sampler)
			SDL_ReleaseGPUSampler(device, sampler);
		for (size_t i = 0; i < window_count; ++i)
			if (claimed[i])
				SDL_ReleaseWindowFromGPUDevice(device, windows[i]);
		SDL_DestroyGPUDevice(device);
	}
	for (size_t i = 0; i < window_count; ++i)
		if (windows[i])
			SDL_DestroyWindow(windows[i]);
	SDL_Quit();
	return result;
}
