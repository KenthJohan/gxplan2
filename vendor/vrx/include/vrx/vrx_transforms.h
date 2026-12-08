#pragma once

#include "vrx/vrx_gring.h"

enum { VRX_TRANSFORM_BYTES = sizeof(float[16]) };

typedef struct {
	vrx_gring_allocator_t *ring;
	uint8_t               *allocated;
	uint32_t               capacity;
} vrx_transforms_t;

bool vrx_transforms_init(vrx_transforms_t *transforms, vrx_gring_allocator_t *ring);
void vrx_transforms_fini(vrx_transforms_t *transforms);

// Begin only after all users of the prior frame and of this slot have completed.
bool vrx_transforms_begin(vrx_transforms_t *transforms, uint32_t frame_index, void *mapped_base);

// Concurrent allocations are supported; initialize all matrices and join writers before validation.
bool vrx_transforms_alloc(vrx_transforms_t *transforms, uint32_t count, vrx_gring_slice_t *slice);
bool vrx_transforms_valid(const vrx_transforms_t *transforms, uint32_t first_index, uint32_t count);
