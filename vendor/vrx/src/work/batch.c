#include "internal.h"

/* Every operation boundary admits a cut. Within an operation, the spans
 * between consecutive executable cuts are indivisible. Any order works
 * iff each span fits alone. Append whole spans while the prefix fits. */
bool work_group(work_build *g, work_profile profile)
{
	if (!profile.binding_supported)
		return fail(g, WORK_UNSUPPORTED, "binding unsupported", 0, 0);
	if (g->live_count && !profile.classify)
		return fail(g, WORK_INVALID, "missing operation classifier", 0, 0);
	work_plan  *p        = &g->plan;
	size_t      capacity = 0, first = 0;
	work_batch *current = NULL;
	for (size_t i = 0; i < g->live_count; ++i) {
		const work_operation *op      = g->nodes[g->order[i]].step.operation;
		work_support          support = profile.classify(profile.context, op);
		if (!support.supported)
			return fail(g, WORK_UNSUPPORTED, "operation unsupported", op->id, 0);
		if (op->break_before)
			current = NULL;
		if (op->record_count > SIZE_MAX - first)
			return exhausted(g);
		size_t start = 0;
		for (size_t j = 0; j < op->record_count; ++j) {
			if (j + 1 < op->record_count && !(op->records[j].split_after && profile.carry_snapshot))
				continue;
			size_t count = j + 1 - start;
			if (count > profile.capacity)
				return fail(g, WORK_UNSUPPORTED, "indivisible record span exceeds capacity", op->id, count);
			if (!current || current->batch_class != support.batch_class || current->count > profile.capacity - count) {
				if (p->batch_count == capacity) {
					work_batch *next = work_grow(p->batches, &capacity, sizeof(*next));
					if (!next)
						return exhausted(g);
					p->batches = next;
				}
				current  = p->batches + p->batch_count++;
				*current = (work_batch){first, count, support.batch_class};
			} else {
				current->count += count;
			}
			start = j + 1;
			first += count;
		}
		if (op->break_after)
			current = NULL;
	}
	return true;
}
