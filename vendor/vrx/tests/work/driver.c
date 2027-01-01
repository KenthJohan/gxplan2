/* Exercise the same driver with independent keys, parallel arcs and
 * multiple root sets. No cell binding, search or renderer dependency. */
#include <stdint.h>
typedef uint32_t work_index;
#include "../../src/work/graph/state.h"

typedef const unsigned *work_keys;
typedef struct {
	uint64_t before, after;
	unsigned reasons;
} work_edge;
typedef struct {
	work_graph graph;
	size_t     choices, staged;
	bool       cycle, fail_stage;
} work_domain;

typedef bool work_declarations;
typedef enum { SAFE,
	BLOCKED,
	STAGE_FAILURE } work_storage;
enum { DATA = 1,
	ORDER   = 2,
	HAZARD  = 4 };

static inline unsigned work_graph_key(work_keys keys, work_index i)
{
	return keys[i];
}

#include "../../src/work/graph/compile.h"

static bool declare_dependencies(work_domain *d, bool cyclic)
{
	work_graph *g = &d->graph;
	assert(!g->arc_count);
	return work_graph_link(g, 0, 1, ORDER) && work_graph_link(g, 0, 1, DATA) &&
	       work_graph_link(g, 1, 2, ORDER) && (!cyclic || work_graph_link(g, 2, 0, HAZARD));
}

static bool report_exhaustion(work_domain *d)
{
	(void)d;
	abort();
}

static bool report_cycle(work_domain *d, const work_arc *a)
{
	assert(a->before == 0 && a->after == (d->choices ? 2u : 1u));
	assert(a->reasons == (d->choices ? ORDER : DATA));
	d->cycle = true;
	return false;
}

static bool seed_roots(work_domain *d, size_t i)
{
	work_graph *g = &d->graph;
	assert(i == d->choices && g->arc_count == 3 && !g->live_count);
	for (work_index j = 0; j < g->count; ++j)
		assert(g->order[j] == j && !g->nodes[j].live && !g->nodes[j].seen);
	++d->choices;
	if (i == 1)
		work_graph_seed(g, 1);
	else if (i != 2) {
		work_graph_seed(g, 0);
		work_graph_seed(g, 2);
	}
	return true;
}

static bool prepare_storage(work_domain *d, work_storage storage)
{
	return storage != BLOCKED || d->choices != 4 || work_graph_link(&d->graph, 2, 0, HAZARD);
}

static bool stage_projection(work_domain *d, size_t i, size_t prefix)
{
	work_graph *g = &d->graph;
	assert(d->staged == i && prefix == (i == 0 || i == 3 ? 4u : 3u));
	assert(g->live_count == (i == 2 ? 0u : 2u));
	if (g->live_count)
		assert(g->order[0] == 0 && g->order[1] == (i == 1 ? 1u : 2u));
	if (d->fail_stage && i == 3)
		return false;
	++d->staged;
	return true;
}

static void discard_projection(work_domain *d, size_t i)
{
	assert(d->staged == i + 1);
	--d->staged;
}

int main(void)
{
	const unsigned         keys[] = {7, 5, 1};
	work_graph_input       input  = {.count = 3, .choices = 4, .keys = keys};
	const work_graph_rules rules  = {
	 .data                 = DATA,
	 .order                = ORDER,
	 .declare_dependencies = declare_dependencies,
	 .report_exhaustion    = report_exhaustion,
	 .report_cycle         = report_cycle,
	 .seed_roots           = seed_roots,
	 .prepare_storage      = prepare_storage,
	 .stage_projection     = stage_projection,
	 .discard_projection   = discard_projection,
    };
	for (work_storage mode = SAFE; mode <= STAGE_FAILURE; ++mode) {
		work_domain d = {.fail_stage = mode == STAGE_FAILURE};
		input.storage = mode;
		assert(work_graph_compile(&d, &input, &rules) == (mode == SAFE));
		assert(d.choices == 4 && d.staged == (mode == SAFE ? 4u : 0u) && d.cycle == (mode == BLOCKED));
		work_graph_release(&d.graph);
	}
	work_domain d      = {0};
	input.declarations = true;
	assert(!work_graph_compile(&d, &input, &rules) && d.cycle && !d.choices && !d.staged);
	work_graph_release(&d.graph);
}
