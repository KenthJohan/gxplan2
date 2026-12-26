#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

/* The caller holds a live reference throughout retain. Publication and
 * synchronization with new readers belong to the owner. */
static inline bool vrx_refcount_retain(_Atomic uint32_t *references)
{
	uint32_t count = atomic_load_explicit(references, memory_order_relaxed);
	do {
		if (count == UINT32_MAX)
			return false;
	} while (!atomic_compare_exchange_weak_explicit(references, &count, count + 1, memory_order_relaxed, memory_order_relaxed));
	return true;
}

/* Consume one owned reference. Only the last releaser destroys the object. */
static inline bool vrx_refcount_release(_Atomic uint32_t *references)
{
	return atomic_fetch_sub_explicit(references, 1, memory_order_acq_rel) == 1;
}
