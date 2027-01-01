#ifndef WORK_TEST_REGIONS_H
#define WORK_TEST_REGIONS_H

#include "../../src/work/compiler/internal.h"

typedef size_t work_class_item;
typedef size_t work_class_table;

static inline int work_class_compare(const size_t *classes, const size_t *a, const size_t *b)
{
	return (classes[*a] > classes[*b]) - (classes[*a] < classes[*b]);
}

/* A proof applies only to [first, end) in the prepared order. The
 * crossing arcs, destinations and executor classes belong to Work. */
typedef struct {
	size_t end, records;
	bool   free_order, inverted;
	size_t arcs, destinations, order_checks;
} region_proof;

static bool movable(const work_build *g, size_t rank, size_t first, region_proof *region)
{
	const work_step      *step = &g->steps[rank];
	const work_operation *op   = step->operation;
	if (op->record_count != 1 || op->break_before || op->break_after)
		return false;
	for (size_t k = g->graph.nodes[rank].incoming; k; k = g->graph.arcs[k - 1].incoming) {
		++region->arcs;
		if (g->graph.nodes[g->graph.arcs[k - 1].before].pending == first)
			return false;
	}
	/* A possible clobber also owns a destination. The source table is
	 * sorted by location, so test both neighbours for reuse. */
	const work_source *sources = g->plan.sources;
	for (size_t w = 0; w < step->write_count; ++w) {
		++region->destinations;
		size_t        id = step->writes[w];
		work_location at = sources[id].location;
		if ((id && work_same_location(at, sources[id - 1].location)) ||
		    (id + 1 < g->plan.source_count && work_same_location(at, sources[id + 1].location)))
			return false;
	}
	return true;
}

/* Walk once, left to right. Every incoming predecessor is already marked
 * with its region start. Breaks follow their owners. Only a fixed neighbour
 * can impose a gap at the edge of a freely permutable piece. */
static region_proof work_analyze_region(const work_build *g, size_t first, bool check_order)
{
	region_proof region = {.end = first, .free_order = true};
	do {
		size_t                i    = region.end++;
		size_t                rank = g->graph.order[i];
		const work_operation *op   = g->steps[rank].operation;
		/* The final sort consumed all pending counts. */
		g->graph.nodes[rank].pending = first;
		region.records += op->record_count;
		region.free_order = region.free_order && movable(g, rank, first, &region);
		if (check_order && region.free_order && i > first && !region.inverted) {
			++region.order_checks;
			region.inverted = work_class_compare(g->classes, g->graph.order + i - 1, g->graph.order + i) > 0;
		}
		if (op->break_after || region.end == g->graph.live_count)
			break;
	} while (!g->steps[g->graph.order[region.end]].operation->break_before);
	return region;
}

#endif
