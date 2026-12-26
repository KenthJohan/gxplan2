#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static inline bool vrx_layout_size(size_t count, size_t stride, size_t *bytes)
{
	if (!stride || count > SIZE_MAX / stride)
		return false;
	*bytes = count * stride;
	return true;
}

/* Offsets are relative to a malloc-aligned base. An empty column still
 * gets an aligned address. Publish neither result on failure. */
static inline bool vrx_layout_append(size_t *bytes, size_t *offset, size_t count, size_t stride, size_t alignment)
{
	if (!alignment || (alignment & (alignment - 1)) || alignment > _Alignof(max_align_t))
		return false;
	size_t padding = (-*bytes) & (alignment - 1);
	size_t length;
	if (padding > SIZE_MAX - *bytes || !vrx_layout_size(count, stride, &length))
		return false;
	size_t start = *bytes + padding;
	if (length > SIZE_MAX - start)
		return false;
	*offset = start;
	*bytes  = start + length;
	return true;
}

#define VRX_LAYOUT_COLUMN(bytes, offset, type, count) vrx_layout_append(&(bytes), &(offset), (count), sizeof(type), _Alignof(type))

static inline void *vrx_layout_at(void *base, size_t offset)
{
	return (unsigned char *)base + offset;
}
