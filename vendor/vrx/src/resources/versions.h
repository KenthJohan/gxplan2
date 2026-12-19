#pragma once
#include "vrx/vrx_logical.h"

bool vrx_texture_valid(vrx_texture_view_t view);
bool vrx_region_valid(vrx_region_t extent);
bool vrx_region_resolve(vrx_region_t extent, vrx_region_t *range);
bool vrx_upload_version_current(const vrx_version_t *version);
