#pragma once
#include "field.h"
#include "../../../support/rendering/shaders/arrow_layout.h"
#include <vrx.h>

typedef struct {
	vrx_renderer_t       *renderer;
	vrx_geometry_t        mesh;
	vrx_buffer_handle_t   arrows;
	vrx_pipeline_handle_t scene, overlay;
	vrx_compute_handle_t  generate;
	vrx_material_handle_t material;
	vrx_texture_view_t    target;
} Scene;

typedef struct {
	uint32_t             declared, live;
	vrx_renderer_stats_t renderer;
} FrameStats;

bool render_frame(const Scene *scene, const Field *field, Vec2 scale, bool arrows, FrameStats *stats);
