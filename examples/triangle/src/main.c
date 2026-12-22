#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../support/rendering/example.h"

typedef struct {
	vrx_geometry_t        geometry;
	vrx_pipeline_handle_t triangle, particles;
	vrx_material_handle_t material;
} Scene;

static bool submit_draws(vrx_renderer_t *renderer, const Scene *scene)
{
	vrx_gring_slice_t transform;
	if (!vrx_renderer_alloc(renderer, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, model_layout}, &transform))
		return false;
	const float model_matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	memcpy(transform.cpu_ptr, model_matrix, sizeof(model_matrix));
	vrx_gcmd_indexed_t cmd = {
	.geometry       = scene->geometry,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	cmd.instances         = transform.destination;
	cmd.instance_owner    = transform.instance_owner;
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
	example_options_t options  = {0};
	int               result   = 1;
	uint64_t          frames   = 0;
	SDL_Window       *window   = NULL;
	vrx_renderer_t   *renderer = NULL;
	if (!example_options(argc, argv, &options) || !SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE | (options.vulkan ? SDL_WINDOW_VULKAN : 0));
	if (!window)
		goto cleanup;
	renderer = example_renderer(window, options.vulkan);
	Scene scene;
	if (!renderer || !triangle_mesh(renderer, &scene.geometry) ||
	    !example_pipeline(renderer, window, options.vulkan, &triangle_shader, &scene.triangle) ||
	    !example_pipeline(renderer, window, options.vulkan, &particles_shader, &scene.particles) ||
	    !example_material(renderer, options.vulkan, &scene.material))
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
		if (options.frames > 0 && frames >= (uint64_t)options.frames)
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
