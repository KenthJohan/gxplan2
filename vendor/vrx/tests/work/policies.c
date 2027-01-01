#include "check.h"
#include "regions.h"
#include "classes.h"
#include <string.h>

typedef struct {
	size_t       *scratch;
	const size_t *grouped;
	work_choice   choice;
} selection;

/* Two runs fit in the unprocessed suffix of the allocation. Preserve
 * improved pieces in the first half, filling unchanged gaps from the
 * original. A single whole-order merge can lend either run directly. */
static void keep_piece(selection *best, const size_t *original, size_t first, size_t n,
bool whole, const size_t *improved)
{
	if (whole) {
		best->grouped = improved;
		return;
	}
	if (!best->grouped && improved) {
		best->grouped = best->scratch;
		memcpy(best->scratch, original, first * sizeof(*original));
	}
	if (best->grouped && improved != best->scratch + first)
		memcpy(best->scratch + first, improved ? improved : original + first, n * sizeof(*original));
}

static bool schedule_classes(work_build *g, work_profile profile, bool select, work_policy_stats *stats,
selection *best)
{
	size_t count = g->graph.live_count;
	if (select && work_at_bound(count, profile.capacity, g->initial_batches))
		return true;

	size_t records    = 0;
	bool   whole_free = false;
	for (size_t first = 0; first < count;) {
		region_proof region = work_analyze_region(g, first, select);
		size_t       n      = region.end - first;
		records += region.records;
		stats->steps += n;
		stats->arcs += region.arcs;
		stats->destinations += region.destinations;
		stats->order_checks += region.order_checks;

		work_method method       = work_select_interval(n, region.free_order, region.inverted);
		whole_free               = region.free_order && n == count;
		work_class_result result = {0};
		if (select ? method == WORK_GROUP_INTERVAL : region.free_order && n > 1) {
			if (!best->scratch) {
				if (count > SIZE_MAX / sizeof(size_t) / 2)
					return report_exhaustion(g);
				size_t bytes  = 2 * count * sizeof(size_t);
				best->scratch = malloc(bytes);
				if (!best->scratch)
					return report_exhaustion(g);
				stats->scratch_bytes = bytes;
				++stats->allocations;
			}
			size_t before = select && whole_free ? g->initial_batches : 0;
			result        = work_group_classes(g->graph.order + first, g->classes, n, profile.capacity, before, best->scratch + first);
			best->choice.batches -= result.saved;
			++stats->regions;
			stats->scored += result.scored;
			stats->comparisons += result.comparisons;
			stats->copies += result.copies;
		}
		keep_piece(best, g->graph.order, first, n, n == count, result.order);
		first = region.end;
	}
	stats->saved = g->initial_batches - best->choice.batches;

	/* A swap can move a break owner. Compare its entire order with the
	 * entire grouped candidate. Equal gains favour stable grouping. */
	if (select && !whole_free && !work_at_bound(records, profile.capacity, best->choice.batches)) {
		work_choice exchange;
		stats->trials = count - 1;
		if (!work_exchange(g, profile, &exchange))
			return false;
		if (exchange.batches < best->choice.batches) {
			best->choice  = exchange;
			best->grouped = NULL;
		}
	}
	return true;
}

work_diagnostic compile_comparison(const work_program *program, work_binding binding,
work_profile profile, work_policy policy, work_policy_stats *stats, work_plan *plan)
{
	*stats = (work_policy_stats){0};
	if (policy == WORK_ADJACENT)
		return work_compile(program, binding, profile, plan);

	work_build g    = {0};
	bool       ok   = work_prepare_schedule(&g, program, binding, profile);
	selection  best = {.choice.batches = g.initial_batches};
	if (ok && policy != WORK_STABLE)
		ok = schedule_classes(&g, profile, policy == WORK_SELECT, stats, &best);
	if (ok && best.grouped) {
		memcpy(g.graph.order, best.grouped, g.graph.live_count * sizeof(*g.graph.order));
		stats->committed = g.graph.live_count;
	}
	free(best.scratch);
	work_diagnostic result = work_finish(&g, profile, ok ? &best.choice : NULL, plan);
	CHECK(result.status != WORK_OK || plan->batch_count == best.choice.batches);
	return result;
}
