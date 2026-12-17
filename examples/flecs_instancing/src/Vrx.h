#pragma once

#include <flecs.h>
#include <vrx.h>

typedef struct {
	float angle;
} Transform;

typedef struct {
	vrx_transforms_t *transforms;
	vrx_encoder_t     encoder;
	vrx_geometry_t    geometry;
	uint32_t          sequence;
	const char       *error;
} RenderContext;

extern ECS_COMPONENT_DECLARE(Transform);
extern ECS_TAG_DECLARE(Renderable);
extern ECS_COMPONENT_DECLARE(RenderContext);

void VrxImport(ecs_world_t *world);
