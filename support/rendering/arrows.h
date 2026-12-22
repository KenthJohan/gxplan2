#pragma once
#include "pipelines.h"
#include "array_vert.h"
#include "arrows_spv.h"
#include <vrx.h>

static const vertex_shader_t    array_shader = {array_vert, sizeof(array_vert), {0}, false};
static const vrx_compute_desc_t arrow_shader = {
.code       = arrows_comp,
.code_bytes = sizeof(arrows_comp),
.reads      = 2,
.writes     = 1};
