#include <SDL3/SDL.h>
#include "Vrx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../support/rendering/example.h"

enum { INITIAL_COUNT = 12 };

static void Rotate(ecs_iter_t *it)
{
	Transform *transforms = ecs_field(it, Transform, 0);
	for (int i = 0; i < it->count; ++i)
		transforms[i].angle += 0.6f * it->delta_time;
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
	ecs_world_t      *world    = ecs_init();
	ECS_IMPORT(world, Vrx);

	ecs_system_init(world,
	&(ecs_system_desc_t){
	.phase       = EcsOnUpdate,
	.query.terms = {{.id = ecs_id(Transform), .inout = EcsInOut}},
	.callback    = Rotate,
	});

	for (unsigned i = 0; i < INITIAL_COUNT; ++i) {
		ecs_entity_t entity = ecs_new(world);
		ecs_set(world, entity, Transform, {i * 6.2831853f / INITIAL_COUNT});
		ecs_add(world, entity, Renderable);
	}

	if (!example_options(argc, argv, &options) || !SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("Flecs + VRX", WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE | (options.vulkan ? SDL_WINDOW_VULKAN : 0));
	if (!window)
		goto cleanup;
	renderer          = example_renderer(window, options.vulkan);
	RenderContext ctx = {.renderer = renderer};
	if (!renderer || !triangle_mesh(renderer, &ctx.geometry) ||
	    !example_pipeline(renderer, window, options.vulkan, &triangle_shader, &ctx.pipeline) ||
	    !example_material(renderer, options.vulkan, &ctx.material))
		goto cleanup;
	ecs_singleton_set_ptr(world, RenderContext, &ctx);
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
		if (!running)
			break;

		if (!vrx_renderer_begin(renderer, &desc))
			goto cleanup;
		RenderContext *render = ecs_singleton_get_mut(world, RenderContext);
		render->encoder       = vrx_renderer_encoder(renderer, 0);
		render->sequence      = 0;
		render->error         = NULL;
		running               = ecs_progress(world, 0);
		const char *error     = ecs_singleton_get(world, RenderContext)->error;
		if (error || !running) {
			vrx_renderer_cancel(renderer);
			if (error) {
				SDL_SetError("%s", error);
				goto cleanup;
			}
			break;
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
	ecs_fini(world);
	if (!vrx_renderer_destroy(renderer)) {
		fprintf(stderr, "VRX teardown failed: %s\n", SDL_GetError());
		return 1;
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
