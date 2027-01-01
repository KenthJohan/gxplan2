#ifndef WORK_CLASSES_H
#define WORK_CLASSES_H

#include "../../src/work/prefix.h"

/* A freely permutable interval of unit records, closed at both ends,
 * with positive capacity. The caller has established executor support.
 * Ranks index the caller's class table. Scratch holds two n-rank runs.
 * Pass the known positive score or zero for an unscored subinterval.
 * No operation, graph, binding or payload belongs to this algorithm. */
typedef struct {
	size_t scored, comparisons, copies, committed, saved;
} work_class_result;

static size_t work_class_batches(const size_t *order, const size_t *classes, size_t n, size_t capacity,
work_class_result *result)
{
	work_prefix prefix = {0};
	for (size_t i = 0; i < n; ++i) {
		work_run run = {1, 1, classes[order[i]], false, false};
		work_prefix_take(&prefix, capacity, &run);
		++result->scored;
	}
	return prefix.batches;
}

static work_class_result work_group_classes(size_t *order, const size_t *classes, size_t n,
size_t capacity, size_t before, size_t *scratch)
{
	work_class_result result = {0};
	if (!before)
		before = work_class_batches(order, classes, n, capacity, &result);
	const size_t *src = order;
	size_t       *dst = scratch;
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
					take_left = classes[src[left]] <= classes[src[right]];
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
		result.saved = before - after;
		for (size_t i = 0; i < n; ++i) {
			order[i] = src[i];
			++result.committed;
		}
	}
	return result;
}

#endif
