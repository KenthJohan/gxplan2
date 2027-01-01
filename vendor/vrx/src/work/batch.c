#include "internal.h"
#include "classes.h"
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

typedef enum {
	INITIAL,
	TRIAL,
	EMIT
} partition_pass;

/* Classify while scoring the first safe order. The ready heap is dead
 * after storage search, so its slots can hold classes by node rank for
 * every subsequent scan. Only the winning order needs output storage. */
static bool partition(work_build *g, work_profile profile, partition_pass pass, size_t *batches)
{
	size_t     *classes = g->queue;
	work_prefix prefix  = {0};
	size_t      first   = 0;
	for (size_t i = 0; i < g->live_count; ++i) {
		size_t                id = g->order[i];
		const work_operation *op = g->nodes[id].step.operation;
		if (pass == INITIAL) {
			work_support support = profile.classify(profile.context, op);
			if (!support.supported)
				return fail(g, WORK_UNSUPPORTED, "operation unsupported", op->id, 0);
			classes[id] = support.batch_class;
			if (op->record_count > SIZE_MAX - first)
				return exhausted(g);
		}
		for (size_t start = 0; start < op->record_count;) {
			size_t   end = span_end(op, start, profile.carry_snapshot);
			work_run run = {1, end - start, classes[id], !start && op->break_before,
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
typedef size_t work_exchange_item;

static inline work_exchange_item *work_exchange_at(work_exchange_input *input, size_t i)
{
	return &input->graph->order[i];
}

#include "exchange.h"

static inline work_score work_exchange_score(work_exchange_input *input, size_t right, size_t *count)
{
	work_build *g = input->graph;
	/* In the trial order the original predecessor is on the right. */
	if (right && (required(g, g->order[right], g->order[right - 1]) || !work_safe_order(g)))
		return WORK_FORBIDDEN;
	return partition(g, *input->profile, right ? TRIAL : INITIAL, count) ? WORK_SCORED : WORK_SCORE_ERROR;
}

static bool same_location(work_location a, work_location b)
{
	return a.allocation == b.allocation && a.offset == b.offset;
}

/* In a safe order every incoming predecessor has already been visited.
 * The exhausted heap's pending counts now hold one-based positions.
 * Internal arcs forbid free permutation, including ordered effects. */
static bool movable(const work_build *g, const work_node *node, size_t first, work_class_stats *stats)
{
	const work_operation *op = node->step.operation;
	if (op->record_count != 1 || op->break_before || op->break_after)
		return false;
	for (size_t k = node->incoming; k; k = g->arcs[k - 1].incoming) {
		++stats->arcs;
		if (g->nodes[g->arcs[k - 1].before].pending > first)
			return false;
	}
	/* Sources are sorted by location. Exclude every reused destination,
	 * even an unread clobber, without enumerating pairs or readers. */
	const work_source *sources = g->plan.sources;
	for (size_t w = 0; w < node->step.write_count; ++w) {
		++stats->destinations;
		size_t        id = node->step.writes[w];
		work_location at = sources[id].location;
		if ((id && same_location(at, sources[id - 1].location)) ||
		    (id + 1 < g->plan.source_count && same_location(at, sources[id + 1].location)))
			return false;
	}
	return true;
}

static bool schedule_classes(work_build *g, size_t capacity, size_t *best, work_class_stats *stats)
{
	size_t *scratch    = NULL;
	size_t  first      = 0;
	bool    free_order = true;
	for (size_t i = 0; i < g->live_count; ++i) {
		work_node *node = g->nodes + g->order[i];
		++stats->steps;
		node->pending = i + 1;
		free_order    = free_order && movable(g, node, first, stats);
		/* Only a forced gap or the end closes a piece. The piece
		 * containing the break owner stays fixed, so the gap survives. */
		if (i + 1 < g->live_count && !node->step.operation->break_after &&
		    !g->nodes[g->order[i + 1]].step.operation->break_before)
			continue;
		size_t n = i + 1 - first;
		if (free_order && n > 1) {
			if (!scratch) {
				if (g->live_count > SIZE_MAX / sizeof(*scratch) / 2)
					return exhausted(g);
				stats->scratch_bytes = 2 * g->live_count * sizeof(*scratch);
				scratch              = malloc(stats->scratch_bytes);
				if (!scratch)
					return exhausted(g);
				++stats->allocations;
			}
			work_class_result result = work_group_classes(g->order + first, g->queue, n, capacity, scratch);
			++stats->regions;
			stats->scored += result.scored;
			stats->comparisons += result.comparisons;
			stats->copies += result.copies;
			stats->committed += result.committed;
			stats->saved += result.saved;
		}
		first      = i + 1;
		free_order = true;
	}
	free(scratch);
	*best -= stats->saved;
	if (stats->committed)
		work_lifetimes(g);
	return true;
}

bool work_group(work_build *g, work_profile profile, work_policy policy, work_class_stats *stats)
{
	if (!profile.binding_supported)
		return fail(g, WORK_UNSUPPORTED, "binding unsupported", 0, 0);
	if (g->live_count && !profile.classify)
		return fail(g, WORK_INVALID, "missing operation classifier", 0, 0);
	size_t best;
	if (policy == WORK_ADJACENT) {
		work_exchange_input input = {g, &profile};
		if (!work_choose_exchange(&input, g->live_count, &best))
			return false;
		/* Even a rejected trial wrote its own intervals. */
		work_lifetimes(g);
	} else if (!partition(g, profile, INITIAL, &best))
		return false;
	if (policy == WORK_BY_CLASS && !schedule_classes(g, profile.capacity, &best, stats))
		return false;
	work_plan *p = &g->plan;
	p->batches   = calloc(best, sizeof(*p->batches));
	if (best && !p->batches)
		return exhausted(g);
	return partition(g, profile, EMIT, &p->batch_count);
}
