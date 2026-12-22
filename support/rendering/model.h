#pragma once
#include <vrx.h>

/* Column-major mat4 read by the indexed triangle shader. */
static const vrx_layout_t model_layout = {1, sizeof(float[16]), 64};
