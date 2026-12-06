#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

static bool create_triangle(SDL_GPUDevice *device, SDL_Window *window,
SDL_GPUGraphicsPipeline **pipelines, vrx_sdlgpu_mesh_t *mesh)
{
	const vertex_t vertices[] = {
	{{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}},
	{{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}},
	{{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}},
	};
	const uint16_t         indices[]       = {0, 1, 2};
	SDL_GPUShader         *vertex_shader    = NULL;
	SDL_GPUShader         *particles_shader = NULL;
	SDL_GPUShader         *fragment_shader  = NULL;
	SDL_GPUTransferBuffer *transfer         = NULL;
	bool                   result           = false;

	SDL_GPUShaderCreateInfo shader_info = {
	.code_size           = sizeof(triangle_vert),
	.code                = (const Uint8 *)triangle_vert,
	.entrypoint          = "main",
	.format              = SDL_GPU_SHADERFORMAT_SPIRV,
	.stage               = SDL_GPU_SHADERSTAGE_VERTEX,
	.num_uniform_buffers = 1,
	};
	vertex_shader = SDL_CreateGPUShader(device, &shader_info);
	if (!vertex_shader)
		goto cleanup;
	shader_info.code_size           = sizeof(triangle_frag);
	shader_info.code                = (const Uint8 *)triangle_frag;
	shader_info.stage               = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shader_info.num_uniform_buffers = 0;
	fragment_shader                 = SDL_CreateGPUShader(device, &shader_info);
	if (!fragment_shader)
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
	SDL_GPUColorTargetDescription     color_target  = {.format = SDL_GetGPUSwapchainTextureFormat(device, window)};
	SDL_GPUGraphicsPipelineCreateInfo pipeline_info = {
	.vertex_shader      = vertex_shader,
	.fragment_shader    = fragment_shader,
	.vertex_input_state = {.vertex_buffer_descriptions = &vertex_buffer, .num_vertex_buffers = 1, .vertex_attributes = attributes, .num_vertex_attributes = 2},
	.primitive_type     = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
	.target_info        = {.color_target_descriptions = &color_target, .num_color_targets = 1},
	};
	pipelines[0] = SDL_CreateGPUGraphicsPipeline(device, &pipeline_info);
	if (!pipelines[0])
		goto cleanup;
	shader_info.code_size           = sizeof(particles_vert);
	shader_info.code                = (const Uint8 *)particles_vert;
	shader_info.stage               = SDL_GPU_SHADERSTAGE_VERTEX;
	shader_info.num_uniform_buffers = 1;
	particles_shader = SDL_CreateGPUShader(device, &shader_info);
	if (!particles_shader)
		goto cleanup;
	pipeline_info.vertex_shader = particles_shader;
	pipelines[1] = SDL_CreateGPUGraphicsPipeline(device, &pipeline_info);
	if (!pipelines[1])
		goto cleanup;

	SDL_GPUBufferCreateInfo buffer_info = {.usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = sizeof(vertices)};
	mesh->vertex_buffer                 = SDL_CreateGPUBuffer(device, &buffer_info);
	if (!mesh->vertex_buffer)
		goto cleanup;
	buffer_info.usage  = SDL_GPU_BUFFERUSAGE_INDEX;
	buffer_info.size   = sizeof(indices);
	mesh->index_buffer = SDL_CreateGPUBuffer(device, &buffer_info);
	mesh->index_size   = SDL_GPU_INDEXELEMENTSIZE_16BIT;
	if (!mesh->index_buffer)
		goto cleanup;

	SDL_GPUTransferBufferCreateInfo transfer_info = {
	.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
	.size  = sizeof(vertices) + sizeof(indices),
	};
	transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
	if (!transfer)
		goto cleanup;
	Uint8 *data = SDL_MapGPUTransferBuffer(device, transfer, false);
	if (!data)
		goto cleanup;
	memcpy(data, vertices, sizeof(vertices));
	memcpy(data + sizeof(vertices), indices, sizeof(indices));
	SDL_UnmapGPUTransferBuffer(device, transfer);
	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(device);
	if (!commands)
		goto cleanup;
	SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
	if (!copy) {
		SDL_CancelGPUCommandBuffer(commands);
		goto cleanup;
	}
	SDL_GPUTransferBufferLocation source      = {.transfer_buffer = transfer, .offset = 0};
	SDL_GPUBufferRegion           destination = {.buffer = mesh->vertex_buffer, .offset = 0, .size = sizeof(vertices)};
	SDL_UploadToGPUBuffer(copy, &source, &destination, false);
	source.offset      = sizeof(vertices);
	destination.buffer = mesh->index_buffer;
	destination.size   = sizeof(indices);
	SDL_UploadToGPUBuffer(copy, &source, &destination, false);
	SDL_EndGPUCopyPass(copy);
	result = SDL_SubmitGPUCommandBuffer(commands);

cleanup:
	if (transfer)
		SDL_ReleaseGPUTransferBuffer(device, transfer);
	if (fragment_shader)
		SDL_ReleaseGPUShader(device, fragment_shader);
	if (particles_shader)
		SDL_ReleaseGPUShader(device, particles_shader);
	if (vertex_shader)
		SDL_ReleaseGPUShader(device, vertex_shader);
	return result;
}

int main(int argc, char **argv)
{
	int                     frame_limit = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	int                     result      = 1;
	SDL_Window             *window      = NULL;
	SDL_GPUDevice          *device      = NULL;
	SDL_GPUGraphicsPipeline *pipelines[2] = {NULL};
	vrx_sdlgpu_mesh_t       mesh         = {0};
	bool                    claimed      = false;
	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", 800, 600, SDL_WINDOW_RESIZABLE);
	if (!window)
		goto cleanup;
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	if (!device)
		goto cleanup;
	if (!SDL_ClaimWindowForGPUDevice(device, window))
		goto cleanup;
	claimed = true;
	if (!create_triangle(device, window, pipelines, &mesh))
		goto cleanup;
	mesh.index_count = 3;

	vrx_backend_sdlgpu_t backend;
	vrx_backend_sdlgpu_init(&backend, device, window);
	vrx_sdlgpu_material_t material = {0};
	backend.pipelines              = pipelines;
	backend.pipeline_count         = 2;
	backend.materials              = &material;
	backend.material_count         = 1;
	backend.meshes                 = &mesh;
	backend.mesh_count             = 1;
	vrx_stream_t stream;
	vrx_stream_init(&stream, 1, 64, 4096);
	result       = 0;
	bool running = true;
	int  frames  = 0;
	while (running) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		}
		if (!running)
			break;
		vrx_gcmd_mesh_t draw = {
		.model_matrix   = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
		.mesh_buffer_id = 0,
		.index_count    = 3,
		};
		vrx_gcmd_particles_t particles = {
		.emitter_pos    = {0.0f, 0.0f, 0.0f, 0.0f},
		.mesh_buffer_id = 0,
		.particle_count = 32,
		};
		vrx_stream_submit_mesh(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 0), &draw);
		vrx_stream_submit_particles(&stream, 0, VRX_KEY_MAKE(0, 1, 0, 0), &particles);
		if (!vrx_backend_sdlgpu_execute(&backend, &stream)) {
			result = 1;
			break;
		}
		vrx_stream_clear(&stream);
		if (frame_limit > 0 && ++frames >= frame_limit)
			break;
	}
	vrx_stream_fini(&stream);
	vrx_backend_sdlgpu_fini(&backend);

cleanup:
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	if (device) {
		SDL_WaitForGPUIdle(device);
		if (mesh.vertex_buffer)
			SDL_ReleaseGPUBuffer(device, mesh.vertex_buffer);
		if (mesh.index_buffer)
			SDL_ReleaseGPUBuffer(device, mesh.index_buffer);
		for (size_t i = 0; i < SDL_arraysize(pipelines); ++i) {
			if (pipelines[i])
				SDL_ReleaseGPUGraphicsPipeline(device, pipelines[i]);
		}
		if (claimed)
			SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
