#pragma once
#include "field.h"
#include "../../../support/rendering/shaders/arrow_layout.h"
#include <vrx.h>

static const vrx_layout_t asteroid_layout = {2, sizeof(Asteroid), 16};

typedef struct {
	vrx_renderer_t       *renderer;
	vrx_execution_plan_t *plan;
	vrx_geometry_t        mesh;
	Vec2                  projection;
	vrx_buffer_handle_t   arrows;
	vrx_pipeline_handle_t scene, overlay;
	vrx_compute_handle_t  generate;
	vrx_material_handle_t material;
	vrx_texture_view_t    target;
} Scene;

vrx_execution_plan_t *scene_plan(const Scene *scene);
vrx_frame_outcome_t   render_frame(const Scene *scene, const Field *field, bool arrows);
