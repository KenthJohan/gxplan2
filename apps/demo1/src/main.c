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
	.num_storage_buffers = 2,
	.num_uniform_buffers = 1,
	};
	vertex = SDL_CreateGPUShader(device, &shader);
	if (!vertex)
		goto cleanup;
	shader.code_size = sizeof(particles_vert);
	shader.code      = (const Uint8 *)particles_vert;
	shader.num_storage_buffers = 0;
	particles        = SDL_CreateGPUShader(device, &shader);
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

static bool submit_draws(vrx_stream_t *stream, vrx_t2_sdlgpu_t *backend, uint64_t frame)
{
	const vertex_t vertices[] = {
	{{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}},
	{{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}},
	{{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}},
	};
	const uint16_t    indices16[] = {0, 1, 2};
	const uint32_t    indices32[] = {0, 1, 2};
	const bool        use_32      = frame % 2 != 0;
	const uint32_t    index_bytes = use_32 ? sizeof(indices32) : sizeof(indices16);
	const uint32_t    index_size  = use_32 ? sizeof(uint32_t) : sizeof(uint16_t);
	vrx_gring_allocator_t *ring   = &backend->ring;
	backend->buffers[1].index_size = (uint8_t)index_size;
	vrx_gring_slice_t vertex, index, transform;
	if (!vrx_gring_alloc(ring, VRX_GRING_VERTEX, sizeof(vertices), alignof(vertex_t), &vertex) ||
	    !vrx_gring_alloc(ring, VRX_GRING_INDEX, index_bytes, index_size, &index) ||
	    !vrx_gring_alloc(ring, VRX_GRING_STORAGE, sizeof(float[16]), 64, &transform))
		return SDL_SetError("VRX ring allocation failed");
	memcpy(vertex.cpu_ptr, vertices, sizeof(vertices));
	if (use_32)
		memcpy(index.cpu_ptr, indices32, index_bytes);
	else
		memcpy(index.cpu_ptr, indices16, index_bytes);
	const float model_matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	memcpy(transform.cpu_ptr, model_matrix, sizeof(model_matrix));
	vrx_gcmd_indexed_t cmd = {
	.vbo_handle         = vertex.buffer_handle,
	.ibo_handle         = index.buffer_handle,
	.vertex_byte_offset = vertex.byte_offset,
	.index_byte_offset  = index.byte_offset,
	.count              = 3,
	.instance_count     = 1,
	.transform_index    = transform.byte_offset / sizeof(float[16]),
	};
	if (!vrx_stream_submit_indexed(stream, 0, VRX_KEY_MAKE(0, 0, 0, 0), &cmd))
		return SDL_SetError("VRX stream is full");
	vrx_gcmd_array_t particles = {
	.model_matrix       = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
	.vbo_handle         = vertex.buffer_handle,
	.vertex_byte_offset = vertex.byte_offset,
	.count              = 3,
	.instance_count     = 32,
	};
	if (!vrx_stream_submit_array(stream, 0, VRX_KEY_MAKE(1, 1, 0, 0), &particles))
		return SDL_SetError("VRX stream is full");
	return true;
}

int main(int argc, char **argv)
{
	int                      frame_limit  = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	int                      result       = 1;
	uint64_t                 frames       = 0;
	SDL_Window              *window       = NULL;
	SDL_GPUDevice           *device       = NULL;
	SDL_GPUGraphicsPipeline *pipelines[2] = {NULL};
	vrx_t2_sdlgpu_t          backend      = {0};
	vrx_stream_t             stream       = {0};
	vrx_t2cmd_list_t         commands;
	bool                     claimed      = false;
	vrx_t2cmd_list_init(&commands);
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
	    !vrx_t2_sdlgpu_init(&backend, device, window, 4096))
		goto cleanup;
	vrx_sdlgpu_material_t material = {0};
	backend.pipelines              = pipelines;
	backend.pipeline_count         = 2;
	backend.materials              = &material;
	backend.material_count         = 1;
	if (!vrx_stream_init(&stream, 1, 64, 4096)) {
		SDL_SetError("VRX stream initialization failed");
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

		if (!vrx_t2_sdlgpu_begin(&backend))
			goto cleanup;

		if (!submit_draws(&stream, &backend, frames))
			goto cleanup;

		vrx_stream_rsort(&stream);

		if (!vrx_t2cmd_compile(&commands, &stream, &backend.ring)) {
			SDL_SetError("VRX Tier 2 compilation failed");
			goto cleanup;
		}

		if (!vrx_t2_sdlgpu_submit(&backend, &commands))
			goto cleanup;

		vrx_stream_clear(&stream);
		
		++frames;
		if (frame_limit > 0 && frames >= (uint64_t)frame_limit)
			break;
	}
	result = 0;
cleanup:
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	vrx_stream_fini(&stream);
	vrx_t2cmd_list_free(&commands);
	if (device) {
		SDL_WaitForGPUIdle(device);
		vrx_t2_sdlgpu_fini(&backend);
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
