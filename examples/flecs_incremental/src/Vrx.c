#include "Vrx.h"
#include "../../../support/rendering/model.h"
#include <string.h>

ECS_COMPONENT_DECLARE(VrxElement);
ECS_COMPONENT_DECLARE(VrxRender);

static ECS_CTOR(VrxElement, element, {
	*element = (VrxElement){0};
})

static ECS_DTOR(VrxRender, render, {
	if (render->previous)
		vrx_elements_release(render->previous);
	if (render->current)
		vrx_elements_release(render->current);
	if (render->edit)
		vrx_elements_release(render->edit);
})

static vrx_element_desc_t description(Color color)
{
	return (vrx_element_desc_t){.geometry = 1, .material = color, .pipeline = 1, .layout = model_layout};
}

static void write_tile(VrxRender *render, VrxElement *handle, Tile tile, Color color)
{
	if (handle->generation) {
		if (!vrx_element_update(render->edit, *handle, description(color)))
			render->error = "Cannot update tile material";
	} else {
		// Choose a destination once. Later poses are independent of identity.
		*handle = vrx_element_insert(render->edit, tile.y * COLUMNS + tile.x, description(color));
		if (!handle->generation)
			render->error = "Cannot insert tile";
	}
}

static void ColorChanged(ecs_iter_t *it)
{
	VrxRender *render = ecs_field(it, VrxRender, 3);
	if (render->full)
		return;
	const Color *colors  = ecs_field(it, Color, 0);
	const Tile  *tiles   = ecs_field(it, Tile, 1);
	VrxElement  *handles = ecs_field(it, VrxElement, 2);
	for (int i = 0; i < it->count; i++)
		write_tile(render, &handles[i], tiles[i], colors[i]);
}

static void TileRemoved(ecs_iter_t *it)
{
	VrxRender        *render  = ecs_field(it, VrxRender, 1);
	const VrxElement *handles = ecs_field(it, VrxElement, 0);
	for (int i = 0; i < it->count; i++) {
		if (!vrx_element_remove(render->edit, handles[i]))
			render->error = "Cannot remove tile";
	}
}

bool begin_edit(ecs_world_t *world, bool full)
{
	VrxRender *render = ecs_singleton_get_mut(world, VrxRender);
	render->full      = full;
	render->edit      = render->current ? vrx_elements_edit(render->current) : vrx_elements_create(SLOTS);
	if (!render->edit)
		return false;

	// Save just what the old reader needs before any entity can move or disappear.
	render->saved_count = 0;
	ecs_iter_t it       = ecs_each(world, Tile);
	while (ecs_each_next(&it)) {
		const Tile       *tiles   = ecs_field(&it, Tile, 0);
		const VrxElement *handles = ecs_table_get(world, it.table, VrxElement, it.offset);
		bool              tilted  = ecs_table_has_id(world, it.table, Tilted);
		for (int i = 0; i < it.count; i++)
			render->saved[render->saved_count++] = (VrxTile){handles[i], tiles[i], tilted};
	}
	return true;
}

bool publish_edit(ecs_world_t *world)
{
	VrxRender *render = ecs_singleton_get_mut(world, VrxRender);
	if (render->full) {
		ecs_iter_t it = ecs_each(world, Tile);
		while (ecs_each_next(&it)) {
			const Tile  *tiles   = ecs_field(&it, Tile, 0);
			const Color *colors  = ecs_table_get(world, it.table, Color, it.offset);
			VrxElement  *handles = ecs_table_get(world, it.table, VrxElement, it.offset);
			for (int i = 0; i < it.count; i++)
				write_tile(render, &handles[i], tiles[i], colors[i]);
		}
	}
	if (render->error || !vrx_elements_publish(render->edit))
		return false;
	if (render->previous)
		vrx_elements_release(render->previous);
	if (render->current)
		render->revision++;
	render->previous = render->current;
	render->current  = render->edit;
	render->edit     = NULL;
	return true;
}

bool cancel_replacement(ecs_world_t *world, ecs_entity_t entity, Color color)
{
	const VrxRender     *render = ecs_singleton_get(world, VrxRender);
	VrxElement           old    = *ecs_get(world, entity, VrxElement);
	vrx_element_table_t *edit   = vrx_elements_edit(render->current);
	if (!edit)
		return false;
	// Never install the candidate handle on the live entity.
	bool ok = vrx_element_remove(edit, old) && vrx_element_insert(edit, old.slot, description(color)).generation;
	vrx_elements_release(edit);
	return ok;
}

static bool allocate_models(VrxRender *render, uint32_t count, vrx_gring_slice_t *slice)
{
	if (vrx_renderer_alloc(render->renderer, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, count, model_layout}, slice))
		return true;
	render->error = "Cannot allocate tile transforms";
	return false;
}

static bool draw_tile(VrxRender *render, const vrx_element_table_t *table, VrxTile instance,
const vrx_gring_slice_t *slice, uint32_t index)
{
	const vrx_element_desc_t *desc = vrx_element_get(table, instance.handle);
	if (!desc) {
		render->error = "Stale tile handle";
		return false;
	}
	const Paint   *paint = &render->palette[desc->material];
	const uint32_t side  = table == render->current;
	const float    dx = 1.0f / (COLUMNS + 2), dy = 2.0f / (ROWS + 2);
	float          x = side - 0.5f + dx * ((int)instance.position.x - COLUMNS / 2);
	float          y = dy * (ROWS / 2 - (int)instance.position.y);
	float          a = instance.tilted ? 0.5f : 1.0f, b = instance.tilted ? 0.5f : 0.0f;
	const float    model[16] = {
    a * dx, b * dy, 0, 0,
    -b * dx, a * dy, 0, 0,
    0, 0, 1, 0,
    x, y, 0, 1};
	float(*models)[16] = slice->cpu_ptr;
	memcpy(models[index], model, sizeof(model));

	vrx_render_draw_t  draw = {.pipeline = render->pipeline, .material = paint->material, .sequence = side * SLOTS + instance.handle.slot};
	vrx_gcmd_indexed_t tile = {
	.geometry       = paint->tile,
	.instances      = slice->destination,
	.instance_owner = slice->instance_owner,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE};
	tile.instances.byte_offset += index * desc->layout.stride;
	tile.instances.byte_size = desc->layout.stride;
	if (!vrx_render_indexed(render->encoder, draw, &tile)) {
		render->error = vrx_encoder_error();
		return false;
	}
	return true;
}

static void DrawPrevious(ecs_iter_t *it)
{
	VrxRender        *render = ecs_field(it, VrxRender, 0);
	vrx_gring_slice_t slice;
	if (!allocate_models(render, render->saved_count, &slice))
		return;
	for (uint32_t i = 0; i < render->saved_count; i++) {
		if (!draw_tile(render, render->previous, render->saved[i], &slice, i))
			return;
	}
}

static void DrawTiles(ecs_iter_t *it)
{
	const Tile       *tiles   = ecs_field(it, Tile, 0);
	const VrxElement *handles = ecs_field(it, VrxElement, 1);
	bool              tilted  = ecs_field_is_set(it, 2);
	VrxRender        *render  = ecs_field(it, VrxRender, 3);
	vrx_gring_slice_t slice;
	if (render->error || !allocate_models(render, it->count, &slice))
		return;
	for (int i = 0; i < it->count; i++) {
		VrxTile instance = {handles[i], tiles[i], tilted};
		if (!draw_tile(render, render->current, instance, &slice, i))
			return;
	}
}

void VrxImport(ecs_world_t *world)
{
	ECS_MODULE(world, Vrx);
	ECS_IMPORT(world, Tiles);
	ECS_COMPONENT_DEFINE(world, VrxElement);
	ECS_COMPONENT_DEFINE(world, VrxRender);
	ecs_set_hooks(world, VrxElement, {.ctor = ecs_ctor(VrxElement)});
	ecs_set_hooks(world, VrxRender, {.dtor = ecs_dtor(VrxRender)});
	ecs_add_pair(world, ecs_id(Tile), EcsWith, ecs_id(VrxElement));

	const ecs_term_t context = {.id = ecs_id(VrxRender), .src.id = ecs_id(VrxRender), .inout = EcsInOut};
	ecs_observer(world, {.events     = {EcsOnSet},
	                    .query.terms = {
	                    {.id = ecs_id(Color), .inout = EcsIn},
	                    {.id = ecs_id(Tile), .inout = EcsIn},
	                    {.id = ecs_id(VrxElement), .inout = EcsInOut},
	                    context},
	                    .callback = ColorChanged});
	ecs_observer(world, {.events     = {EcsOnRemove},
	                    .query.terms = {{.id = ecs_id(VrxElement)}, context},
	                    .callback    = TileRemoved});

	ecs_system(world, {.phase      = EcsPreStore,
	                  .query.terms = {context},
	                  .callback    = DrawPrevious});
	ecs_system(world, {.phase      = EcsOnStore,
	                  .query.terms = {
	                  {.id = ecs_id(Tile), .inout = EcsIn},
	                  {.id = ecs_id(VrxElement), .inout = EcsIn},
	                  {.id = Tilted, .oper = EcsOptional, .inout = EcsInOutNone},
	                  context},
	                  .callback = DrawTiles});
}
