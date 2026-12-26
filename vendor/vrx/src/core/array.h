#pragma once

#include <stdint.h>
#include <stdlib.h>

/* Return the storage by value so owners can assign even a pointer to an
 * array directly. Only success changes capacity. The owner publishes the
 * returned pointer before using the array or attempting another reserve. */
typedef struct {
	void *data;
	enum { VRX_ARRAY_OK,
		VRX_ARRAY_OVERFLOW,
		VRX_ARRAY_NOMEM } error;
} vrx_array_result_t;

static inline vrx_array_result_t vrx_array_resize(void *data, size_t elements, size_t stride)
{
	if (!elements || elements > SIZE_MAX / stride)
		return (vrx_array_result_t){data, VRX_ARRAY_OVERFLOW};
	void *next = realloc(data, elements * stride);
	if (!next)
		return (vrx_array_result_t){data, VRX_ARRAY_NOMEM};
	return (vrx_array_result_t){next, VRX_ARRAY_OK};
}

/* Reserve one append. Spare capacity proves count + 1 fits. At a full
 * nonempty array the doubling bound also proves that increment fits. */
static inline vrx_array_result_t vrx_array_grow(void *data, size_t *capacity, size_t count, size_t initial, size_t stride)
{
	if (count < *capacity)
		return (vrx_array_result_t){data, VRX_ARRAY_OK};
	if (count != *capacity || count > SIZE_MAX / 2)
		return (vrx_array_result_t){data, VRX_ARRAY_OVERFLOW};
	size_t             next   = count ? count * 2 : initial;
	vrx_array_result_t result = vrx_array_resize(data, next, stride);
	if (!result.error)
		*capacity = next;
	return result;
}

/* Keep any trailing elements separate until the sum fits both domains. */
static inline vrx_array_result_t vrx_array_reserve(void *data, uint32_t *capacity, size_t count, size_t extra, size_t stride)
{
	if (extra > SIZE_MAX - count || count + extra > UINT32_MAX)
		return (vrx_array_result_t){data, VRX_ARRAY_OVERFLOW};
	size_t next = count + extra;
	if (next <= *capacity)
		return (vrx_array_result_t){data, VRX_ARRAY_OK};
	vrx_array_result_t result = vrx_array_resize(data, next, stride);
	if (!result.error)
		*capacity = (uint32_t)next;
	return result;
}
