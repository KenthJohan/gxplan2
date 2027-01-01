#pragma once
#include "vrx/vrx_logical.h"

bool vrx_texture_valid(vrx_texture_view_t view);
bool vrx_region_valid(vrx_region_t extent);
bool vrx_region_resolve(vrx_region_t extent, vrx_region_t *range);
bool vrx_upload_version_current(const vrx_version_t *version);
bool vrx_producer_version(const vrx_gring_allocator_t *ring, uint64_t generation, uint32_t request, vrx_version_id_t id, vrx_version_t *out);

static inline uint64_t vrx_region_backing(vrx_region_t r)
{
	return r.kind == VRX_BUFFER_RANGE ? r.buffer.buffer.id : r.texture.texture.id;
}

/* Validated coordinates in the same version or allocation. Zero kind means empty. */
vrx_region_t vrx_region_intersection(vrx_region_t a, vrx_region_t b);

static inline bool vrx_same_storage(const vrx_version_t *a, const vrx_version_t *b)
{
	if (a->extent.kind != b->extent.kind || a->slot != b->slot)
		return false;
	return a->slot || (vrx_region_backing(a->extent) && vrx_region_backing(a->extent) == vrx_region_backing(b->extent));
}
