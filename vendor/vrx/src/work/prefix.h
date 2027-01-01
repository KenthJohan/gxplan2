#ifndef WORK_PREFIX_H
#define WORK_PREFIX_H

#include <stdbool.h>
#include <stddef.h>

/* Private, fixed-order scan. Start at zero. Only the open batch can
 * accept more work. A required break closes it by clearing used. */
typedef struct {
	size_t batches, used, batch_class;
} work_prefix;

/* Positive units and width. All intermediate unit boundaries permit
 * cuts. The caller guarantees the complete record count fits size_t. */
typedef struct {
	size_t units, width, batch_class;
	bool   before, after;
} work_run;

/* Consume one maximal slice, returning its record count (zero if
 * infeasible). The caller advances its native cursor by this count.
 * The slice belongs to batch prefix->batches - 1. */
static inline size_t work_prefix_take(work_prefix *prefix, size_t capacity, work_run *run)
{
	if (run->width > capacity)
		return 0;
	if (!prefix->used || run->before || prefix->batch_class != run->batch_class ||
	    run->width > capacity - prefix->used) {
		++prefix->batches;
		prefix->batch_class = run->batch_class;
		prefix->used        = 0;
	}
	/* One unit is known to fit. Only repeated units need division. */
	size_t units = run->units;
	if (units > 1) {
		size_t fit = (capacity - prefix->used) / run->width;
		if (fit < units)
			units = fit;
	}
	size_t count = units * run->width;
	run->units -= units;
	run->before  = false;
	prefix->used = !run->units && run->after ? 0 : prefix->used + count;
	return count;
}

#endif
