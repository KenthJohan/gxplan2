#ifndef WORK_ORDER_H
#define WORK_ORDER_H

#include <stddef.h>

/* Right is the second position of an adjacent pair. Zero keeps the
 * supplied order. Trial reads and the final decision use the same indices. */
typedef struct {
	size_t batches, right;
} work_choice;

static inline size_t work_position(size_t i, size_t right)
{
	if (right && i == right)
		return i - 1;
	return i + 1 == right ? i + 1 : i;
}

#endif
