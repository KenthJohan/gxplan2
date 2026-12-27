#include "Sdl.h"
#include "Surfaces.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <limits.h>
#include <stdio.h>

ECS_COMPONENT_DECLARE(SdlWindow);
ECS_TAG_DECLARE(SdlFailed);

static void fail(ecs_world_t *world, const char *reason)
{
	fprintf(stderr, "Flecs SDL failed: %s\n", reason);
	ecs_singleton_add(world, SdlFailed);
	ecs_quit(world);
}

static void CreateWindows(ecs_iter_t *it)
{
	const Window *windows = ecs_field(it, Window, 0);
	for (int i = 0; i < it->count; i++) {
		Window size = windows[i];
		if (!size.width || !size.height || size.width > INT_MAX || size.height > INT_MAX) {
			fail(it->stage, "Window dimensions must be positive and fit in an int");
			it->interrupted_by = it->system;
			return;
		}

		ecs_entity_t entity = it->entities[i];
		const char  *name   = ecs_get_name(it->stage, entity);
		SDL_Window  *handle = SDL_CreateWindow(name ? name : "Flecs modules", size.width, size.height, SDL_WINDOW_RESIZABLE);
		if (!handle) {
			fail(it->stage, SDL_GetError());
			it->interrupted_by = it->system;
			return;
		}
		ecs_emplace(it->stage, entity, SdlWindow, NULL)->handle = handle;
	}
}

static void close_window(ecs_world_t *world, SDL_WindowID id)
{
	ecs_iter_t it = ecs_each(world, SdlWindow);
	while (ecs_each_next(&it)) {
		const SdlWindow *windows = ecs_field(&it, SdlWindow, 0);
		for (int i = 0; i < it.count; i++) {
			if (SDL_GetWindowID(windows[i].handle) != id)
				continue;

			ecs_entity_t entity = it.entities[i];
			ecs_iter_fini(&it);
			ecs_remove(world, entity, Window);
			if (!ecs_count(world, Window))
				ecs_quit(world);
			return;
		}
	}
}

static void PollEvents(ecs_iter_t *it)
{
	SDL_Event event;
	while (SDL_PollEvent(&event)) {
		if (event.type == SDL_EVENT_QUIT)
			ecs_quit(it->world);
		else if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
			close_window(it->world, event.window.windowID);
	}
}

static void WindowRemoved(ecs_iter_t *it)
{
	for (int i = 0; i < it->count; i++)
		ecs_remove(it->stage, it->entities[i], SdlWindow);
}

static ECS_ON_REMOVE(SdlWindow, window, {
	SDL_DestroyWindow(window->handle);
})

static void quit_video(void *ctx)
{
	(void)ctx;
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	if (!SDL_WasInit(0))
		SDL_Quit();
}

void SdlImport(ecs_world_t *world)
{
	ECS_MODULE(world, Sdl);
	ECS_IMPORT(world, Surfaces);
	ECS_COMPONENT_DEFINE(world, SdlWindow);
	ECS_TAG_DEFINE(world, SdlFailed);

	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
		fail(world, SDL_GetError());
		return;
	}

	// Release video with the component type, after its last window is gone.
	ecs_set_hooks(world, SdlWindow, {.flags = ECS_TYPE_HOOK_COPY_ILLEGAL | ECS_TYPE_HOOK_COPY_CTOR_ILLEGAL, .on_remove = ecs_on_remove(SdlWindow), .ctx_free = quit_video});
	ecs_observer(world, {.events     = {EcsOnRemove},
	                    .query.terms = {{.id = ecs_id(Window)}},
	                    .callback    = WindowRemoved});

	ecs_system(world, {.phase      = EcsPreFrame,
	                  .query.terms = {{.id = ecs_id(Window), .inout = EcsIn},
	                  {.id = ecs_id(SdlWindow), .oper = EcsNot, .inout = EcsOut}},
	                  .callback    = CreateWindows});

	// Poll once after creation has merged. Each close must see earlier closes.
	ecs_system(world, {.phase = EcsOnLoad, .immediate = true, .callback = PollEvents});
}
