#ifndef WORK_CLASSES_H
#define WORK_CLASSES_H

#include "../../src/work/prefix.h"

/* Supply work_class_item, work_class_table and work_class_compare.
 * The comparison must order whole batch classes, with zero exactly
 * for equal classes. Movement is a separate proof by the caller. */
typedef enum {
	WORK_KEEP_ORDER,
	WORK_GROUP_INTERVAL,
	WORK_TRY_EXCHANGE
} work_method;

/* Each item contributes at least one record. After support, nonempty
 * work has positive capacity. A zero score means still unscored. */
static inline bool work_at_bound(size_t n, size_t capacity, size_t score)
{
	return n < 2 || capacity == 1 || (score && score == 1 + (n - 1) / capacity);
}

/* A closed interval of freely permutable units can attain the class
 * bound. With two units or sorted keys it already does. Without that
 * certificate, score legal exchanges from the original order. */
static inline work_method work_select_interval(size_t n, bool certified, bool inverted)
{
	if (!certified)
		return WORK_TRY_EXCHANGE;
	return n > 2 && inverted ? WORK_GROUP_INTERVAL : WORK_KEEP_ORDER;
}

typedef struct {
	const work_class_item *order; /* Borrowed from scratch on improvement. */
	size_t                 saved;
	size_t                 scored, comparisons, copies; /* Observations only. */
} work_class_result;

static size_t work_class_batches(const work_class_item *order, const work_class_table *classes, size_t n, size_t capacity,
work_class_result *result)
{
	work_prefix prefix = {0};
	size_t      key    = 0;
	for (size_t i = 0; i < n; ++i) {
		/* Only equality with the previous unit matters to the prefix. */
		if (i && work_class_compare(classes, order + i - 1, order + i))
			key = i;
		work_run run = {1, 1, key, false, false};
		work_prefix_take(&prefix, capacity, &run);
		++result->scored;
	}
	return prefix.batches;
}

/* Two n-entry runs. Keep the original until a strict improvement.
 * Pass the known score or zero for an unscored subinterval. */
static work_class_result work_group_classes(const work_class_item *order, const work_class_table *classes, size_t n,
size_t capacity, size_t before, work_class_item *scratch)
{
	work_class_result result = {0};
	if (!before)
		before = work_class_batches(order, classes, n, capacity, &result);
	const work_class_item *src = order;
	work_class_item       *dst = scratch;
	/* The two buffers leave the original intact on ties. Their combined
	 * extent also bounds twice any width or index used here. */
	for (size_t width = 1; width < n; width *= 2) {
		for (size_t start = 0; start < n;) {
			size_t mid  = n - start < width ? n : start + width;
			size_t end  = n - mid < width ? n : mid + width;
			size_t left = start, right = mid;
			for (size_t i = start; i < end; ++i) {
				bool take_left = right == end;
				if (left < mid && right < end) {
					++result.comparisons;
					take_left = work_class_compare(classes, src + left, src + right) <= 0;
				}
				dst[i] = src[take_left ? left++ : right++];
				++result.copies;
			}
			start = end;
		}
		src = dst;
		dst = dst == scratch ? scratch + n : scratch;
	}
	size_t after = work_class_batches(src, classes, n, capacity, &result);
	if (after < before) {
		result.order = src;
		result.saved = before - after;
	}
	return result;
}

#endif
