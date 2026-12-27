#pragma once

#include <flecs.h>

enum { COLUMNS = 11,
	ROWS       = 9 };

typedef struct {
	uint32_t x, y;
} Tile;

typedef enum { Night = 1,
	Steel,
	Ocean,
	Mint,
	Gold,
	Coral,
	PaletteSize } Color;

extern ECS_COMPONENT_DECLARE(Tile);
extern ECS_COMPONENT_DECLARE(Color);
extern ECS_TAG_DECLARE(Tilted);

void TilesImport(ecs_world_t *world);
