#include "internal.h"
#include "prefix.h"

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

/* Classify while scoring the first safe order. The ready heap is dead
 * after storage search, so its slots can hold classes by node rank for
 * every subsequent scan. Only the winning order needs output storage. */
bool work_partition(work_build *g, work_profile profile, partition_pass pass, size_t right, size_t *batches)
{
	work_prefix prefix = {0};
	size_t      first  = 0;
	for (size_t i = 0; i < g->live_count; ++i) {
		size_t                id = g->order[work_position(i, right)];
		const work_operation *op = g->nodes[id].step.operation;
		if (pass == INITIAL) {
			work_support support = profile.classify(profile.context, op);
			if (!support.supported)
				return fail(g, WORK_UNSUPPORTED, "operation unsupported", op->id, 0);
			g->classes[id] = support.batch_class;
			if (op->record_count > SIZE_MAX - first)
				return exhausted(g);
		}
		for (size_t start = 0; start < op->record_count;) {
			size_t   end = span_end(op, start, profile.carry_snapshot);
			work_run run = {1, end - start, g->classes[id], !start && op->break_before,
			end == op->record_count && op->break_after};
			if (!work_prefix_take(&prefix, profile.capacity, &run))
				return fail(g, WORK_UNSUPPORTED, "indivisible record span exceeds capacity", op->id, run.width);
			if (pass == EMIT) {
				work_batch *batch = &g->plan.batches[prefix.batches - 1];
				if (!batch->count)
					*batch = (work_batch){first + start, 0, run.batch_class};
				batch->count += run.width;
			}
			start = end;
		}
		first += op->record_count;
	}
	*batches = prefix.batches;
	return true;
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

typedef struct {
	work_build         *graph;
	const work_profile *profile;
} work_exchange_input;

#include "exchange.h"

static inline work_score work_exchange_score(const work_exchange_input *input, size_t right, size_t *count)
{
	work_build *g = input->graph;
	if (required(g, g->order[right - 1], g->order[right]) || !work_safe_order(g, right))
		return WORK_FORBIDDEN;
	return work_partition(g, *input->profile, TRIAL, right, count) ? WORK_SCORED : WORK_SCORE_ERROR;
}

bool work_exchange(work_build *g, work_profile profile, work_choice *choice)
{
	work_exchange_input input = {g, &profile};
	return work_choose_exchange(&input, g->live_count, g->initial_batches, choice);
}
