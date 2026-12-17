#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

#include "../../../support/rendering/pipelines.h"

#include <flecs.h>
#include <math.h>

enum { COUNT = 12 };

typedef struct {
	float angle;
} Transform;

typedef struct {
	unsigned slot;
} Renderable;

static void Rotate(ecs_iter_t *it)
{
	Transform *transforms = ecs_field(it, Transform, 0);
	for (int i = 0; i < it->count; ++i)
		transforms[i].angle += 0.6f * it->delta_time;
}

static bool record_scene(ecs_world_t *world, ecs_query_t *query, vrx_frame_t *frame, vrx_t2_sdlgpu_t *backend)
{
	// One shared mesh and one contiguous matrix allocation for the whole ring.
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
	    !vrx_transforms_alloc(&backend->transforms, COUNT, &transform))
		return SDL_SetError("VRX ring allocation failed");
	memcpy(vertex.cpu_ptr, vertices, sizeof(vertices));
	memcpy(index.cpu_ptr, indices, sizeof(indices));

	float(*models)[16] = transform.cpu_ptr;
	ecs_iter_t it      = ecs_query_iter(world, query);
	while (ecs_query_next(&it)) {
		const Transform  *transforms = ecs_field(&it, Transform, 0);
		const Renderable *objects    = ecs_field(&it, Renderable, 1);
		for (int i = 0; i < it.count; ++i) {
			// Stable application slots keep draw order independent of Flecs table order.
			float c = cosf(transforms[i].angle), s = sinf(transforms[i].angle);
			float model[16] = {
			0.12f * c, 0.16f * s, 0, 0,
			-0.12f * s, 0.16f * c, 0, 0,
			0, 0, 1, 0,
			0.51f * c, 0.68f * s, 0, 1};
			memcpy(models[objects[i].slot], model, sizeof(model));
		}
	}

	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = vertex.destination, .indices = index.destination, .vertex_stride = sizeof(vertex_t), .index_format = VRX_INDEX_U16, .count = 3},
	.transforms     = transform.destination,
	.instance_count = COUNT,
	};
	if (!vrx_encoder_indexed(vrx_frame_encoder(frame, 0), (vrx_draw_t){0}, &draw))
		return SDL_SetError("Cannot record the triangle ring");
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

	ecs_world_t *world = ecs_init();
	ECS_COMPONENT(world, Transform);
	ECS_COMPONENT(world, Renderable);
	ECS_SYSTEM(world, Rotate, EcsOnUpdate, Transform);
	ecs_query_t *query = ecs_query(world, {.terms = {
	                                       {.id = ecs_id(Transform), .inout = EcsIn},
	                                       {.id = ecs_id(Renderable), .inout = EcsIn}}});
	for (unsigned i = 0; i < COUNT; ++i) {
		ecs_entity_t entity = ecs_new(world);
		ecs_set(world, entity, Transform, {i * 6.2831853f / COUNT});
		ecs_set(world, entity, Renderable, {i});
	}

	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("Flecs + VRX", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE);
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
	const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}};
	const vrx_pass_desc_t  pass     = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.05f, 0.06f, 0.09f, 1}},
	     .phases                              = phases,
	     .phase_count                         = 1};
	const vrx_frame_desc_t desc     = {&pass, 1};
	bool                   running  = true;
	while (running) {
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		}
		if (!running || !ecs_progress(world, 0))
			break;

		if (!vrx_t2_sdlgpu_begin(&backend) || !vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc))
			goto cleanup;

		if (!record_scene(world, query, &frame, &backend))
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
	ecs_query_fini(query);
	ecs_fini(world);
	return result;
}
