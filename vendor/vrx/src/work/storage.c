#include "internal.h"

static void mark(work_build *g, const size_t *ids, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		g->definitions[ids[i]].needed = true;
}

static void remap(const work_build *g, size_t *ids, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		ids[i] = g->definitions[ids[i]].index;
}

static int compare(const void *x, const void *y)
{
	const work_source *a = x, *b = y;
	if (a->location.allocation != b->location.allocation)
		return a->location.allocation < b->location.allocation ? -1 : 1;
	if (a->location.offset != b->location.offset)
		return a->location.offset < b->location.offset ? -1 : 1;
	if (a->version->id != b->version->id)
		return a->version->id < b->version->id ? -1 : 1;
	return (a->cell > b->cell) - (a->cell < b->cell);
}

/* Compact the resolved operands once, after culling. Sort the source table
 * by location and stable name so declaration order cannot break a tie. */
static bool bind_sources(work_build *g, work_binding binding)
{
	work_plan *p = &g->plan;
	for (size_t i = 0; i < g->graph.count; ++i) {
		if (!g->graph.nodes[i].live)
			continue;
		work_step s = g->steps[i];
		mark(g, s.reads, s.read_count);
		mark(g, s.writes, s.write_count);
	}
	for (size_t i = 0; i < p->output_count; ++i)
		mark(g, p->outputs[i].reads, p->outputs[i].output->read.region.count);
	size_t n = 0;
	for (size_t i = 0; i < g->definition_count; ++i)
		n += g->definitions[i].needed;
	if (n && !binding.locate)
		return fail(g, WORK_INVALID, "missing binding function", 0, 0);
	p->sources = calloc(n, sizeof(*p->sources));
	if (n && !p->sources)
		return exhausted(g);
	for (size_t i = 0; i < g->definition_count; ++i) {
		work_definition d = g->definitions[i];
		if (!d.needed)
			continue;
		work_location at = binding.locate(binding.context, d.version->id, d.cell);
		if (!at.allocation)
			return fail(g, WORK_UNSAFE, "unassigned cell", d.version->id, d.cell);
		work_source *source = p->sources + p->source_count++;
		*source             = (work_source){.version = d.version, .cell = d.cell, .writer = d.writer == SIZE_MAX ? 0 : name(g, d.writer), .location = at};
	}
	if (n)
		qsort(p->sources, n, sizeof(*p->sources), compare);
	for (size_t i = 0; i < n; ++i) {
		const work_source *s     = p->sources + i;
		size_t             id    = work_lookup(g, s->version, s->cell);
		g->definitions[id].index = i;
	}
	for (size_t i = 0; i < g->graph.count; ++i) {
		if (!g->graph.nodes[i].live)
			continue;
		work_step s = g->steps[i];
		remap(g, s.reads, s.read_count);
		remap(g, s.writes, s.write_count);
	}
	for (size_t i = 0; i < p->output_count; ++i)
		remap(g, p->outputs[i].reads, p->outputs[i].output->read.region.count);
	return true;
}

void work_lifetimes(work_build *g, size_t right)
{
	work_plan *p = &g->plan;
	for (size_t i = 0; i < g->graph.live_count; ++i) {
		work_step step  = g->steps[g->graph.order[work_position(i, right)]];
		size_t    write = 2 * (i + 1);
		for (size_t r = 0; r < step.read_count; ++r)
			p->sources[step.reads[r]].last = write - 1;
		for (size_t w = 0; w < step.write_count; ++w) {
			work_source *s = p->sources + step.writes[w];
			s->first = s->last = write;
		}
	}
	for (size_t i = 0; i < p->output_count; ++i) {
		work_exit out = p->outputs[i];
		for (size_t j = 0; j < out.output->read.region.count; ++j)
			p->sources[out.reads[j]].last = 2 * g->graph.live_count + 1;
	}
}

typedef struct {
	size_t old, next, prefix;
} direction;

/* A before B iff A's installation and every read of A finish before B's
 * write. A read inside B already precedes that write. */
static bool constrain(work_build *g, direction d)
{
	work_graph_undo(&g->graph, d.prefix);
	work_source a = g->plan.sources[d.old], b = g->plan.sources[d.next];
	size_t      dst = work_find(g, b.writer);
	if (a.writer && !work_graph_link(&g->graph, work_find(g, a.writer), dst, 0))
		return exhausted(g);
	for (size_t i = 0; i < g->graph.count; ++i) {
		if (!g->graph.nodes[i].live || i == dst)
			continue;
		work_step step = g->steps[i];
		for (size_t r = 0; r < step.read_count; ++r)
			if (step.reads[r] == d.old) {
				if (!work_graph_link(&g->graph, i, dst, 0))
					return exhausted(g);
				break;
			}
	}
	return true;
}

static bool conflict(const work_plan *p, direction *pair)
{
	for (size_t i = 0; i < p->source_count; ++i) {
		const work_source *a = p->sources + i;
		for (size_t j = i + 1; j < p->source_count; ++j) {
			const work_source *b = p->sources + j;
			if (!work_same_location(a->location, b->location))
				break;
			if (a->last >= b->first && b->last >= a->first) {
				pair->old  = i;
				pair->next = j;
				return true;
			}
		}
	}
	return false;
}

/* A scheduling trial can only accept or discard this concrete order. */
bool work_safe_order(work_build *g, size_t right)
{
	direction pair;
	work_lifetimes(g, right);
	return !conflict(&g->plan, &pair);
}

/* Split only on a witnessed overlap. Every safe extension takes one of
 * these directions. Both exclude this overlap for all descendants, so the
 * finite search needs neither a recursion limit nor an order cutoff. */
bool work_store(work_build *g, work_binding binding)
{
	if (!bind_sources(g, binding))
		return false;
	direction   *alternatives = NULL;
	size_t       used = 0, capacity = 0, exit_at = 2 * g->graph.live_count + 1;
	work_source *sources = g->plan.sources;
	bool         ok      = false;
	direction    d       = {0};
	for (;;) {
		if (!work_graph_order(&g->graph, g->steps, true)) {
			if (!used) {
				fail(g, WORK_UNSAFE, "cyclic storage constraints", sources[d.old].version->id, sources[d.next].version->id);
				break;
			}
			d = alternatives[--used];
		} else {
			work_lifetimes(g, 0);
			if (!conflict(&g->plan, &d)) {
				ok = true;
				break;
			}
			work_source a = sources[d.old], b = sources[d.next];
			bool        ab = b.writer && a.last != exit_at;
			bool        ba = a.writer && b.last != exit_at;
			/* Same installation instant or two terminal claims cannot
			 * be repaired by any order, even earlier choices. */
			if (a.writer == b.writer || (!ab && !ba)) {
				fail(g, WORK_UNSAFE, "incompatible storage claims", a.version->id, b.version->id);
				break;
			}
			d.prefix          = g->graph.arc_count;
			direction reverse = {d.next, d.old, d.prefix};
			if (!ab)
				d = reverse;
			else if (ba) {
				if (used == capacity) {
					direction *next = work_grow(alternatives, &capacity, sizeof(*next), 8);
					if (!next) {
						exhausted(g);
						break;
					}
					alternatives = next;
				}
				alternatives[used++] = reverse;
			}
		}
		if (!constrain(g, d))
			break;
	}
	free(alternatives);
	return ok;
}
