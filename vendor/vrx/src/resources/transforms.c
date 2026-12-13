#include "vrx/vrx_transforms.h"
#include "upload.h"
#include <stdlib.h>
#include <string.h>

bool vrx_transforms_init(vrx_transforms_t *transforms, vrx_gring_allocator_t *ring)
{
	if (!transforms || !ring || !ring->uploads)
		return false;
	uint32_t capacity  = ring->uploads->limits.storage_bytes / VRX_TRANSFORM_BYTES;
	uint8_t *allocated = calloc(capacity, sizeof(*allocated));
	if (!allocated)
		return false;
	*transforms = (vrx_transforms_t){ring, allocated, capacity};
	return true;
}

void vrx_transforms_fini(vrx_transforms_t *transforms)
{
	if (!transforms)
		return;
	free(transforms->allocated);
	*transforms = (vrx_transforms_t){0};
}

bool vrx_transforms_begin(vrx_transforms_t *transforms, uint32_t frame_index, void *mapped_base)
{
	if (!transforms || !transforms->allocated || !vrx_gring_begin(transforms->ring, frame_index, mapped_base))
		return false;
	memset(transforms->allocated, 0, transforms->capacity);
	return true;
}

bool vrx_transforms_alloc(vrx_transforms_t *transforms, uint32_t count, vrx_gring_slice_t *slice)
{
	if (!transforms || !transforms->allocated || !count || count > UINT32_MAX / VRX_TRANSFORM_BYTES)
		return false;
	vrx_gring_allocator_t *ring = transforms->ring;
	if (!vrx_gring_alloc(ring, VRX_BUFFER_STORAGE, count * VRX_TRANSFORM_BYTES, VRX_TRANSFORM_BYTES, slice))
		return false;
	uint32_t first = slice->destination.byte_offset / VRX_TRANSFORM_BYTES - ring->frame_index * transforms->capacity;
	memset(transforms->allocated + first, 1, count);
	return true;
}

bool vrx_transforms_valid(const vrx_transforms_t *transforms, uint32_t first_index, uint32_t count)
{
	if (!transforms || !transforms->allocated || !transforms->ring->mapped_base || !count)
		return false;
	uint32_t frame_start = transforms->ring->frame_index * transforms->capacity;
	if (first_index < frame_start)
		return false;
	uint32_t first = first_index - frame_start;
	if (first >= transforms->capacity || count > transforms->capacity - first)
		return false;
	for (uint32_t i = 0; i < count; ++i)
		if (!transforms->allocated[first + i])
			return false;
	return true;
}
