#include "internal.h"
#include "../scheduling/runs.h"

/* A step ends at an implicit legal gap. Consecutive legal gaps
 * describe width-one units. Stop before a wider indivisible span,
 * which needs its own width. Neither case depends on capacity. */
static work_run record_run(const work_operation *op, size_t start, bool carry)
{
	size_t n = op->record_count, end = n, width = n - start;
	if (carry && width > 1) {
		if (op->records[start].split_after) {
			width = 1;
			end   = start + 1;
			while (end < n && (end == n - 1 || op->records[end].split_after))
				++end;
		} else {
			end = start + 2;
			while (end < n && !op->records[end - 1].split_after)
				++end;
			width = end - start;
		}
	}
	return (work_run){.records = end - start, .width = width, .before = !start && op->break_before, .after = end == n && op->break_after, .more = end < n};
}

typedef size_t work_key;
typedef struct {
	work_build  *build;
	work_profile profile;
	size_t       right, records;
	bool         classify;
} work_input;

typedef struct {
	work_batch *batches;
	size_t      count, records;
} work_sink;

static inline size_t rank_at(const work_input *input, size_t i)
{
	return input->build->graph.order[work_position(i, input->right)];
}

/* The ready heap is dead after storage search. Cache one class per
 * rank on the first scan, including when a step has several gaps. */
WORK_SCAN_INLINE bool work_next(work_input *input, size_t i, size_t start, work_key *key, work_run *run)
{
	work_build           *g  = input->build;
	size_t                id = rank_at(input, i);
	const work_operation *op = g->steps[id].operation;
	if (!start && input->classify) {
		work_support support = input->profile.classify(input->profile.context, op);
		if (!support.supported)
			return fail(g, WORK_UNSUPPORTED, "operation unsupported", op->id, 0);
		g->classes[id] = support.batch_class;
		if (op->record_count > SIZE_MAX - input->records)
			return report_exhaustion(g);
		input->records += op->record_count;
	}
	*key = g->classes[id];
	*run = record_run(op, start, input->profile.carry_snapshot);
	return true;
}

static inline bool work_equal(const work_input *input, work_key a, work_key b)
{
	(void)input;
	return a == b;
}

static inline bool work_accept(work_sink *out, work_key key, work_range range)
{
	if (out->batches)
		out->batches[out->count] = (work_batch){out->records, range.count, key};
	++out->count;
	out->records += range.count;
	return true;
}

#include "../scheduling/prefix.h"

bool work_partition(work_build *g, work_profile profile, partition_pass pass, size_t right, size_t *batches)
{
	work_input       input  = {g, profile, right, 0, pass == INITIAL};
	work_sink        out    = {.batches = pass == EMIT ? g->plan.batches : NULL};
	work_scan_result result = work_scan(&input, 0, g->graph.live_count, profile.capacity, &out);
	if (result.width)
		return fail(g, WORK_UNSUPPORTED, "indivisible record span exceeds capacity",
		operation_id_at_rank(g, rank_at(&input, result.position)), result.width);
	if (!result.ok)
		return false;
	*batches = out.count;
	return true;
}

/* The accepted graph stays alive through emission. No sort can
 * overwrite the class table after this point. */
bool work_score_initial(work_build *g, work_profile profile)
{
	if (!profile.binding_supported)
		return fail(g, WORK_UNSUPPORTED, "binding unsupported", 0, 0);
	if (g->graph.live_count && !profile.classify)
		return fail(g, WORK_INVALID, "missing operation classifier", 0, 0);
	g->classes = g->graph.queue;
	return work_partition(g, profile, INITIAL, 0, &g->initial_batches);
}

/* Swapping neighbours reverses just one pair. A longer path would
 * require an intervening step. Storage search arcs have no semantic
 * reason bits and cannot replace checking the new lifetimes. */
static bool required(const work_build *g, size_t a, size_t b)
{
	for (size_t k = g->graph.nodes[a].outgoing; k; k = g->graph.arcs[k - 1].outgoing) {
		const work_arc *arc = g->graph.arcs + k - 1;
		if (arc->after == b && arc->reasons)
			return true;
	}
	return false;
}

typedef struct {
	work_build         *build;
	const work_profile *profile;
} work_exchange_input;

#include "../scheduling/exchange.h"

static inline work_score work_exchange_score(const work_exchange_input *input, size_t right, size_t *count)
{
	work_build *g = input->build;
	if (required(g, g->graph.order[right - 1], g->graph.order[right]) || !work_safe_order(g, right))
		return WORK_FORBIDDEN;
	return work_partition(g, *input->profile, TRIAL, right, count) ? WORK_SCORED : WORK_SCORE_ERROR;
}

bool work_exchange(work_build *g, work_profile profile, work_choice *choice)
{
	work_exchange_input input = {g, &profile};
	return work_choose_exchange(&input, g->graph.live_count, g->initial_batches, choice);
}
