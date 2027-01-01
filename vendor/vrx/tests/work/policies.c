#include "check.h"
#include "../../src/work/internal.h"
#include "classes.h"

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
		if ((id && work_same_location(at, sources[id - 1].location)) ||
		    (id + 1 < g->plan.source_count && work_same_location(at, sources[id + 1].location)))
			return false;
	}
	return true;
}

static bool schedule_classes(work_build *g, size_t capacity, work_class_stats *stats)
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
	g->plan.batch_count -= stats->saved;
	if (stats->committed)
		work_lifetimes(g);
	return true;
}

work_diagnostic compile_comparison(const work_program *program, work_binding binding,
work_profile profile, work_policy policy, work_class_stats *stats, work_plan *plan)
{
	if (policy == WORK_ADJACENT)
		return work_compile(program, binding, profile, plan);

	work_build g = {0};
	*stats       = (work_class_stats){0};
	bool ok      = work_prepare(&g, program, binding, profile) &&
	          work_partition(&g, profile, INITIAL, &g.plan.batch_count);
	if (ok && policy == WORK_BY_CLASS)
		ok = schedule_classes(&g, profile.capacity, stats);
	return work_finish(&g, profile, ok, plan);
}
