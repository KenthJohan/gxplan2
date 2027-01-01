#include "check.h"
#include "../../src/work/internal.h"
#include "classes.h"
#include <string.h>

/* In a safe order every incoming predecessor has already been visited.
 * The exhausted heap's pending counts now hold one-based positions.
 * Internal arcs forbid free permutation, including ordered effects. */
static bool movable(const work_build *g, const work_node *node, size_t first, work_policy_stats *stats)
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
		if ((id && work_same_location(at, sources[id - 1].location)) ||
		    (id + 1 < g->plan.source_count && work_same_location(at, sources[id + 1].location)))
			return false;
	}
	return true;
}

/* In mixed work a neighbour can move a break. Restore the original
 * ranks and keep the class candidate in the unused merge space.
 * Neither candidate needs another classification or storage search. */
static bool choose(work_build *g, work_profile profile, bool compare, size_t *scratch, work_policy_stats *stats)
{
	size_t grouped = g->plan.batch_count - stats->saved;
	if (compare) {
		if (stats->saved) {
			memcpy(scratch, g->order, g->live_count * sizeof(*scratch));
			for (size_t i = 0; i < g->live_count; ++i)
				g->order[g->nodes[scratch[i]].pending - 1] = scratch[i];
		}
		stats->trials = g->live_count - 1;
		if (!work_exchange(g, profile))
			return false;
		if (!stats->saved || g->plan.batch_count < grouped)
			return true;
		memcpy(g->order, scratch, g->live_count * sizeof(*scratch));
	}
	g->plan.batch_count = grouped;
	if (stats->saved)
		work_lifetimes(g);
	return true;
}

/* Initial scoring proved positive capacity for nonempty work and
 * checked that the sum of all record counts fits. Round up safely. */
static size_t capacity_bound(size_t records, size_t capacity)
{
	return 1 + (records - 1) / capacity;
}

static bool schedule_classes(work_build *g, work_profile profile, bool select, work_policy_stats *stats)
{
	/* Each live step contributes at least one record. After support,
	 * nonempty work has positive capacity, even for split operations. */
	if (select && (g->live_count < 2 || profile.capacity == 1 ||
	               g->plan.batch_count == capacity_bound(g->live_count, profile.capacity)))
		return true;

	size_t *scratch    = NULL;
	size_t  first      = 0;
	size_t  records    = 0;
	bool    free_order = true;
	bool    inverted   = false;
	bool    whole      = false;
	for (size_t i = 0; i < g->live_count; ++i) {
		work_node *node = g->nodes + g->order[i];
		++stats->steps;
		records += node->step.operation->record_count;
		node->pending = i + 1;
		free_order    = free_order && movable(g, node, first, stats);
		if (select && free_order && i > first && !inverted) {
			++stats->order_checks;
			inverted = g->queue[g->order[i - 1]] > g->queue[g->order[i]];
		}
		/* Only a forced gap or the end closes a piece. The piece
		 * containing the break owner stays fixed, so the gap survives. */
		if (i + 1 < g->live_count && !node->step.operation->break_after &&
		    !g->nodes[g->order[i + 1]].step.operation->break_before)
			continue;
		size_t n = i + 1 - first;
		whole    = free_order && n == g->live_count;
		/* For one or two unit steps every class is contiguous. A
		 * nondecreasing interval has the same property at any size. */
		if (free_order && (select ? n > 2 && inverted : n > 1)) {
			if (!scratch) {
				if (g->live_count > SIZE_MAX / sizeof(*scratch) / 2)
					return exhausted(g);
				stats->scratch_bytes = 2 * g->live_count * sizeof(*scratch);
				scratch              = malloc(stats->scratch_bytes);
				if (!scratch)
					return exhausted(g);
				++stats->allocations;
			}
			size_t            before = select && whole ? g->plan.batch_count : 0;
			work_class_result result = work_group_classes(g->order + first, g->queue, n, profile.capacity, before, scratch);
			++stats->regions;
			stats->scored += result.scored;
			stats->comparisons += result.comparisons;
			stats->copies += result.copies;
			stats->committed += result.committed;
			stats->saved += result.saved;
		}
		first      = i + 1;
		free_order = true;
		inverted   = false;
	}
	bool compare = select && !whole && g->plan.batch_count - stats->saved > capacity_bound(records, profile.capacity);
	bool ok      = choose(g, profile, compare, scratch, stats);
	free(scratch);
	return ok;
}

work_diagnostic compile_comparison(const work_program *program, work_binding binding,
work_profile profile, work_policy policy, work_policy_stats *stats, work_plan *plan)
{
	*stats = (work_policy_stats){0};
	if (policy == WORK_ADJACENT)
		return work_compile(program, binding, profile, plan);

	work_build g  = {0};
	bool       ok = work_prepare(&g, program, binding, profile);
	if (ok && policy != WORK_STABLE)
		ok = schedule_classes(&g, profile, policy == WORK_SELECT, stats);
	size_t          predicted = g.plan.batch_count;
	work_diagnostic result    = work_finish(&g, profile, ok, plan);
	CHECK(result.status != WORK_OK || plan->batch_count == predicted);
	return result;
}
