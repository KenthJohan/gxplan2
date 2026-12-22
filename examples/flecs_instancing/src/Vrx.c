#include "../../../support/rendering/model.h"
#include "Vrx.h"

#include <math.h>
#include <string.h>

ECS_COMPONENT_DECLARE(Transform);
ECS_TAG_DECLARE(Renderable);
ECS_COMPONENT_DECLARE(RenderContext);

static void Render(ecs_iter_t *it)
{
	RenderContext    *ctx        = ecs_field(it, RenderContext, 2);
	const Transform  *transforms = ecs_field(it, Transform, 0);
	vrx_gring_slice_t slice;
	if (!vrx_renderer_alloc(ctx->renderer, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, it->count, model_layout}, &slice)) {
		ctx->error         = "Cannot allocate triangle transforms";
		it->interrupted_by = it->system;
		return;
	}

	float(*models)[16] = slice.cpu_ptr;
	for (int i = 0; i < it->count; ++i) {
		float       c = cosf(transforms[i].angle), s = sinf(transforms[i].angle);
		const float model[16] = {
		0.12f * c, 0.16f * s, 0, 0,
		-0.12f * s, 0.16f * c, 0, 0,
		0, 0, 1, 0,
		0.51f * c, 0.68f * s, 0, 1};
		memcpy(models[i], model, sizeof(model));
	}

	vrx_gcmd_indexed_t draw = {
	.geometry       = ctx->geometry,
	.instance_owner = slice.instance_owner,
	.instances      = slice.destination,
	.instance_count = it->count,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	if (!vrx_render_indexed(ctx->encoder, (vrx_render_draw_t){.pipeline = ctx->pipeline, .material = ctx->material, .sequence = ctx->sequence++}, &draw)) {
		ctx->error         = vrx_encoder_error();
		it->interrupted_by = it->system;
	}
}

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ECS_COMPONENT_DEFINE(world, Transform);
	ECS_TAG_DEFINE(world, Renderable);
	ECS_COMPONENT_DEFINE(world, RenderContext);

	ecs_system_init(world,
	&(ecs_system_desc_t){
	.phase       = EcsOnStore,
	.query.terms = {
	{.id = ecs_id(Transform), .inout = EcsIn},
	{.id = Renderable, .inout = EcsInOutNone},
	{.id = ecs_id(RenderContext), .src.id = ecs_id(RenderContext), .inout = EcsInOut},
	},
	.callback = Render,
	});
}
