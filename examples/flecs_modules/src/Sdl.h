#pragma once

#include <flecs.h>
#include <SDL3/SDL_video.h>

// Owned by the Sdl module. Borrow the handle while the component is present.
typedef struct {
	SDL_Window *handle;
} SdlWindow;

extern ECS_COMPONENT_DECLARE(SdlWindow);
extern ECS_TAG_DECLARE(SdlFailed);

void SdlImport(ecs_world_t *world);
