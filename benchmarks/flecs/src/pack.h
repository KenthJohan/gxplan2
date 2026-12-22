#pragma once
#include "Vrx.h"

/* Publish one entity's matrix and its remaining contiguous slice. */
static inline void pack_instance(Instance *item, vrx_gring_slice_t slice, unsigned offset)
{
	((Matrix *)slice.cpu_ptr)[offset] = item->model;
	item->slice                       = slice.destination;
	item->slice.byte_offset += offset * sizeof(Matrix);
	item->slice.byte_size -= offset * sizeof(Matrix);
	item->instance_owner = slice.instance_owner;
}
