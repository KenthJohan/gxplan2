/* Included only by the private native selection build, after the
 * exchange scorer. The interval ends and packet validation belong to
 * VRX. Do not copy packet data or manufacture portable operations. */
typedef vrx_entry_t work_class_item;
typedef void        work_class_table; /* Entries point to immutable packets. */

static inline int work_class_compare(const void *table, const vrx_entry_t *a, const vrx_entry_t *b)
{
	(void)table;
	return vrx_compare_class(a->packet, b->packet);
}

#include "../work/classes.h"

#include <string.h>

static work_method analyze_interval(const vrx_entry_t *order, size_t n)
{
	bool certified = true, inverted = false;
	for (size_t i = 0; i < n; ++i) {
		if (!vrx_batch_unit(order[i].packet)) {
			certified = false;
			break;
		}
		if (i && !inverted)
			inverted = work_class_compare(NULL, order + i - 1, order + i) > 0;
	}
	return work_select_interval(n, certified, inverted);
}

static bool select_interval(const work_exchange_input *view, vrx_entry_t *order)
{
	size_t n        = view->interval.end;
	size_t capacity = view->limits.max_instances;
	/* Production state order already groups state-only intervals. */
	if (work_at_bound(n, capacity, 0) || view->interval.state_batches)
		return true;
	work_method method = analyze_interval(order, n);
	if (method == WORK_KEEP_ORDER)
		return true;

	size_t before;
	if (work_exchange_score(view, 0, &before) != WORK_SCORED)
		return false;
	if (method == WORK_TRY_EXCHANGE)
		return exchange_interval(view, order, before);
	if (work_at_bound(n, capacity, before))
		return true;
	if (n > SIZE_MAX / sizeof(*order) / 2)
		return false;
	vrx_entry_t *scratch = malloc(2 * n * sizeof(*order));
	if (!scratch)
		return false;
	work_class_result result = work_group_classes(order, NULL, n, capacity, before, scratch);
	if (result.order)
		memcpy(order, result.order, n * sizeof(*order));
	free(scratch);
	return true;
}
