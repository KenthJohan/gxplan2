#include "internal.h"

/* Every operation boundary admits a cut. Within an operation the gaps
 * the executor can use delimit indivisible spans. */
static size_t span_end(const work_operation *op, size_t start, bool carry)
{
	if (!carry)
		return op->record_count;
	size_t end = start + 1;
	while (end < op->record_count && !op->records[end - 1].split_after)
		++end;
	return end;
}

/* Each span can run alone. Check feasibility once in the stable order,
 * before moving any step or counting batches. */
static bool classify(work_build *g, work_profile profile, size_t *classes)
{
	if (!profile.binding_supported)
		return fail(g, WORK_UNSUPPORTED, "binding unsupported", 0, 0);
	if (g->live_count && !profile.classify)
		return fail(g, WORK_INVALID, "missing operation classifier", 0, 0);
	size_t total = 0;
	for (size_t i = 0; i < g->live_count; ++i) {
		size_t                id      = g->order[i];
		const work_operation *op      = g->nodes[id].step.operation;
		work_support          support = profile.classify(profile.context, op);
		if (!support.supported)
			return fail(g, WORK_UNSUPPORTED, "operation unsupported", op->id, 0);
		classes[id] = support.batch_class;
		if (op->record_count > SIZE_MAX - total)
			return exhausted(g);
		total += op->record_count;
		for (size_t start = 0; start < op->record_count;) {
			size_t end = span_end(op, start, profile.carry_snapshot);
			if (end - start > profile.capacity)
				return fail(g, WORK_UNSUPPORTED, "indivisible record span exceeds capacity", op->id, end - start);
			start = end;
		}
	}
	return true;
}

/* Score and emit with the same longest fitting prefix. A zero count
 * closes the current batch without ever emitting an empty one. */
static size_t partition(const work_build *g, work_profile profile, const size_t *classes, work_batch *out)
{
	size_t     batches = 0, first = 0;
	work_batch current = {0};
	for (size_t i = 0; i < g->live_count; ++i) {
		size_t                id = g->order[i];
		const work_operation *op = g->nodes[id].step.operation;
		if (op->break_before)
			current.count = 0;
		for (size_t start = 0; start < op->record_count;) {
			size_t end   = span_end(op, start, profile.carry_snapshot);
			size_t count = end - start;
			if (!current.count || current.batch_class != classes[id] || count > profile.capacity - current.count) {
				current = (work_batch){first, 0, classes[id]};
				++batches;
			}
			current.count += count;
			if (out)
				out[batches - 1] = current;
			first += count;
			start = end;
		}
		if (op->break_after)
			current.count = 0;
	}
	return batches;
}

/* Swapping neighbours reverses just one pair. A longer path would
 * require an intervening step. Storage search arcs have no semantic
 * reason bits and cannot replace checking the new lifetimes. */
static bool required(const work_build *g, size_t a, size_t b)
{
	for (size_t k = g->nodes[a].outgoing; k; k = g->arcs[k - 1].outgoing) {
		const work_arc *arc = g->arcs + k - 1;
		if (arc->after == b && arc->reasons)
			return true;
	}
	return false;
}

static void exchange(size_t *order, size_t i)
{
	size_t a     = order[i - 1];
	order[i - 1] = order[i];
	order[i]     = a;
}

bool work_group(work_build *g, work_profile profile, work_policy policy)
{
	/* The ready heap is dead after storage search. Reuse its slots by
	 * node rank, so no trial allocates or calls the classifier. */
	size_t *classes = g->queue;
	if (!classify(g, profile, classes))
		return false;
	size_t best = partition(g, profile, classes, NULL);
	if (policy == WORK_ADJACENT) {
		size_t winner = 0;
		for (size_t i = 1; i < g->live_count; ++i) {
			if (required(g, g->order[i - 1], g->order[i]))
				continue;
			exchange(g->order, i);
			if (work_safe_order(g)) {
				size_t count = partition(g, profile, classes, NULL);
				if (count < best) {
					best   = count;
					winner = i;
				}
			}
			exchange(g->order, i);
		}
		if (winner)
			exchange(g->order, winner);
		/* Even a rejected trial wrote its own intervals. */
		work_lifetimes(g);
	}
	work_plan *p = &g->plan;
	p->batches   = calloc(best, sizeof(*p->batches));
	if (best && !p->batches)
		return exhausted(g);
	p->batch_count = partition(g, profile, classes, p->batches);
	return true;
}
