#pragma once

#include "Tiles.h"
#include <vrx.h>

enum { SLOTS = COLUMNS * ROWS };

typedef vrx_element_handle_t VrxElement;

typedef struct {
	vrx_material_handle_t material;
	vrx_geometry_t        tile;
} Paint;

typedef struct {
	VrxElement handle;
	Tile       position;
	bool       tilted;
} VrxTile;

typedef struct {
	vrx_renderer_t       *renderer;
	vrx_encoder_t         encoder;
	vrx_pipeline_handle_t pipeline;
	Paint                 palette[PaletteSize];

	vrx_element_table_t *previous, *current, *edit;
	VrxTile              saved[SLOTS];
	uint32_t             saved_count, revision;
	bool                 full;
	const char          *error;
} VrxRender;

extern ECS_COMPONENT_DECLARE(VrxElement);
extern ECS_COMPONENT_DECLARE(VrxRender);

void VrxImport(ecs_world_t *world);
bool begin_edit(ecs_world_t *world, bool full);
bool publish_edit(ecs_world_t *world);
bool cancel_replacement(ecs_world_t *world, ecs_entity_t entity, Color color);
