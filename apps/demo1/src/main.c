#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

#include "../../../support/rendering/pipelines.h"

static bool submit_draws(vrx_frame_t *frame, vrx_t2_sdlgpu_t *backend)
{
	const vertex_t vertices[] = {
	{{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}},
	{{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}},
	{{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}},
	};
	const uint16_t         indices[] = {0, 1, 2};
	vrx_gring_allocator_t *ring      = &backend->ring;
	vrx_gring_slice_t      vertex, index, transform;
	if (!vrx_gring_alloc(ring, VRX_BUFFER_VERTEX, sizeof(vertices), alignof(vertex_t), &vertex) ||
	    !vrx_gring_alloc(ring, VRX_BUFFER_INDEX, sizeof(indices), alignof(uint16_t), &index) ||
	    !vrx_transforms_alloc(&backend->transforms, 1, &transform))
		return SDL_SetError("VRX ring allocation failed");
	memcpy(vertex.cpu_ptr, vertices, sizeof(vertices));
	memcpy(index.cpu_ptr, indices, sizeof(indices));
	const float model_matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	memcpy(transform.cpu_ptr, model_matrix, sizeof(model_matrix));
	vrx_gcmd_indexed_t cmd = {
	.geometry = {
	.vertices      = vertex.destination,
	.indices       = index.destination,
	.vertex_stride = sizeof(vertex_t),
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	cmd.transforms = transform.destination;
	if (!vrx_encoder_indexed(vrx_frame_encoder(frame, 0), (vrx_draw_t){0}, &cmd))
		return SDL_SetError("VRX frame is full");
	vrx_gcmd_array_t particles = {
	.model_matrix   = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
	.geometry       = {.vertices = cmd.geometry.vertices, .vertex_stride = sizeof(vertex_t), .count = 3},
	.instance_count = 32,
	};
	if (!vrx_encoder_array(vrx_frame_encoder(frame, 0), (vrx_draw_t){.pipeline = 1, .phase = 1}, &particles))
		return SDL_SetError("VRX frame is full");
	return true;
}

enum { WIDTH = 800,
	HEIGHT   = 600 };

int main(int argc, char **argv)
{
	int                      frame_limit  = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	int                      result       = 1;
	uint64_t                 frames       = 0;
	SDL_Window              *window       = NULL;
	SDL_GPUDevice           *device       = NULL;
	SDL_GPUGraphicsPipeline *pipelines[2] = {NULL};
	vrx_t2_sdlgpu_t          backend      = {0};
	vrx_frame_t              frame        = {0};
	vrx_t2cmd_list_t         commands;
	bool                     claimed = false;
	vrx_t2cmd_list_init(&commands);
	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE);
	if (!window)
		goto cleanup;
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	if (!device || !SDL_ClaimWindowForGPUDevice(device, window))
		goto cleanup;
	claimed                         = true;
	const vrx_frame_limits_t limits = {
	.staging_bytes = 4096,
	.vertex_bytes  = 1024,
	.index_bytes   = 512,
	.storage_bytes = 2560,
	.max_uploads   = 128,
	};
	if (!create_pipelines(device, window, pipelines) ||
	    !vrx_t2_sdlgpu_init(&backend, device, window, &limits))
		goto cleanup;
	vrx_sdlgpu_material_t material = {0};
	backend.pipelines              = pipelines;
	backend.pipeline_count         = 2;
	backend.materials              = &material;
	backend.material_count         = 1;
	if (!vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 64, 4096})) {
		SDL_SetError("VRX frame initialization failed");
		goto cleanup;
	}
	const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_STRICT}};
	const vrx_pass_desc_t  pass     = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.05f, 0.06f, 0.09f, 1}},
	     .phases                              = phases,
	     .phase_count                         = 2};
	const vrx_frame_desc_t desc     = {&pass, 1};
	bool                   running  = true;
	while (running) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		}
		if (!running)
			break;

		if (!vrx_t2_sdlgpu_begin(&backend) || !vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc))
			goto cleanup;

		if (!submit_draws(&frame, &backend))
			goto cleanup;

		if (!vrx_frame_compile(&frame, &commands, VRX_COMPILE_OPTIMIZED)) {
			SDL_SetError("VRX Tier 2 compilation failed");
			goto cleanup;
		}

		if (!vrx_t2_sdlgpu_submit(&backend, &commands))
			goto cleanup;

		++frames;
		if (frame_limit > 0 && frames >= (uint64_t)frame_limit)
			break;
	}
	result = 0;
cleanup:
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&commands);
	if (device) {
		if (!vrx_t2_sdlgpu_fini(&backend)) {
			fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
			result = 1;
		}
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
