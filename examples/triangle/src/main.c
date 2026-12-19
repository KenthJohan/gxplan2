#include <SDL3/SDL.h>
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../support/rendering/triangle.h"

typedef struct {
	vrx_geometry_t        geometry;
	vrx_pipeline_handle_t triangle, particles;
	vrx_material_handle_t material;
} Scene;

static bool submit_draws(vrx_renderer_t *renderer, const Scene *scene)
{
	vrx_gring_slice_t transform;
	if (!vrx_renderer_transforms(renderer, 1, &transform))
		return false;
	const float model_matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	memcpy(transform.cpu_ptr, model_matrix, sizeof(model_matrix));
	vrx_gcmd_indexed_t cmd = {
	.geometry       = scene->geometry,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	cmd.transforms        = transform.destination;
	vrx_encoder_t encoder = vrx_renderer_encoder(renderer, 0);
	if (!vrx_render_indexed(encoder, (vrx_render_draw_t){.pipeline = scene->triangle, .material = scene->material}, &cmd))
		return SDL_SetError("%s", vrx_encoder_error());
	vrx_gcmd_array_t particles = {
	.model_matrix   = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
	.geometry       = {.vertices = cmd.geometry.vertices, .vertex_stride = sizeof(vertex_t), .count = 3},
	.instance_count = 32,
	};
	if (!vrx_render_array(encoder, (vrx_render_draw_t){.pipeline = scene->particles, .material = scene->material, .phase = 1}, &particles))
		return SDL_SetError("%s", vrx_encoder_error());
	return true;
}

enum { WIDTH = 800,
	HEIGHT   = 600 };

int main(int argc, char **argv)
{
	int             frame_limit = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	int             result      = 1;
	uint64_t        frames      = 0;
	SDL_Window     *window      = NULL;
	vrx_renderer_t *renderer    = NULL;
	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE);
	if (!window)
		goto cleanup;
	renderer = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .debug = true});
	Scene scene;
	if (!renderer || !triangle_mesh(renderer, &scene.geometry) ||
	    !triangle_pipeline(renderer, window, false, triangle_frag, sizeof(triangle_frag), 0, &scene.triangle) ||
	    !triangle_pipeline(renderer, window, true, triangle_frag, sizeof(triangle_frag), 0, &scene.particles) ||
	    !vrx_sdlgpu_material(renderer, &(vrx_sdlgpu_material_t){0}, &scene.material))
		goto cleanup;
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

		if (!vrx_renderer_begin(renderer, &desc))
			goto cleanup;
		if (!submit_draws(renderer, &scene)) {
			vrx_renderer_cancel(renderer);
			goto cleanup;
		}
		if (!vrx_renderer_end(renderer))
			goto cleanup;

		++frames;
		if (frame_limit > 0 && frames >= (uint64_t)frame_limit)
			break;
	}
	result = 0;
cleanup:
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	if (!vrx_renderer_destroy(renderer)) {
		fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
		return 1;
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
