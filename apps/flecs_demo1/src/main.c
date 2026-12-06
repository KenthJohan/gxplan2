#include <SDL3/SDL.h>
#include <flecs.h>
#include "Vrx.h"

int main(int argc, char **argv)
{
	ecs_world_t *world = ecs_init_w_args(argc, argv);
	ECS_IMPORT(world, Vrx);

	if (!SDL_Init(SDL_INIT_VIDEO)) {
		fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
		return 1;
	}

	bool running = true;
	while (running) {
		SDL_Event event;
		while (SDL_PollEvent(&event))
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		if (!running)
			break;
	}
	SDL_Quit();
	ecs_fini(world);
	return 0;
}
