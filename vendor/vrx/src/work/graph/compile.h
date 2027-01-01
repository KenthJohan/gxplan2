#ifndef WORK_GRAPH_COMPILE_H
#define WORK_GRAPH_COMPILE_H

/* Instantiate with a domain containing work_graph graph, its declaration
 * and storage inputs, and the traversal.h key and edge types. One set of rules
 * applies to all choices. Hooks supply facts and report their own failures.
 * They never sort, rewind or project the graph. */
#include "traversal.h"

typedef struct {
	work_index        count;
	size_t            choices;
	work_keys         keys;
	work_declarations declarations;
	work_storage      storage;
} work_graph_input;

typedef struct {
	work_verdict (*assess_order)(work_domain *, work_constraint *first, work_constraint *other);
	bool (*add_constraint)(work_domain *, work_constraint);
	bool (*report_storage_cycle)(work_domain *, work_constraint);
} work_graph_search;

typedef struct {
	unsigned data, order;
	/* Combining dense pairs in place consumes the structural graph.
	 * Reusable projections preserve parallel arcs and reduce only copies. */
	size_t (*combine_edges)(work_arc *, size_t);
	bool (*declare_dependencies)(work_domain *, work_declarations);
	bool (*report_cycle)(work_domain *, const work_arc *);
	bool (*report_exhaustion)(work_domain *);
	bool (*seed_roots)(work_domain *, size_t choice);
	bool (*prepare_storage)(work_domain *, work_storage);
	const work_graph_search *search;
	/* Stage one complete result or none. Discard earlier results on
	 * failure. Only the final choice may borrow the graph after return. */
	bool (*stage_projection)(work_domain *, size_t choice, size_t prefix);
	void (*discard_projection)(work_domain *, size_t choice);
} work_graph_rules;

typedef struct {
	size_t          prefix;
	work_constraint constraint;
} work_trial;

/* A blocked trial can only resume a saved branch. Rejection, failed
 * growth and failed insertion are terminal, even with branches left.
 * Every new constraint excludes its witnessed conflict in descendants. */
static inline bool work_graph_solve(work_domain *d, work_keys keys, const work_graph_rules *rules)
{
	work_graph              *g      = &d->graph;
	const work_graph_search *search = rules->search;
	work_trial              *stack  = NULL;
	size_t                   used = 0, capacity = 0;
	work_constraint          current  = {0};
	bool                     accepted = false, trial = false;
	for (;;) {
		if (!work_graph_order(g, keys, true)) {
			if (!trial)
				return rules->report_cycle(d, work_graph_cycle(g));
			if (!used) {
				search->report_storage_cycle(d, current);
				break;
			}
			work_trial next = stack[--used];
			work_graph_undo(g, next.prefix);
			current = next.constraint;
		} else {
			work_constraint other;
			work_verdict    verdict = search ? search->assess_order(d, &current, &other) : WORK_ACCEPT;
			if (verdict == WORK_ACCEPT || verdict == WORK_REJECT) {
				accepted = verdict == WORK_ACCEPT;
				break;
			}
			if (verdict == WORK_BRANCH) {
				if (used == capacity) {
					work_trial *next = work_grow(stack, &capacity, sizeof(*next), 8);
					if (!next) {
						rules->report_exhaustion(d);
						break;
					}
					stack = next;
				}
				stack[used++] = (work_trial){g->arc_count, other};
			}
		}
		trial = true;
		if (!search->add_constraint(d, current))
			break;
	}
	free(stack);
	return accepted;
}

static inline bool work_graph_project(work_domain *d, const work_graph_input *input, const work_graph_rules *rules, size_t choice)
{
	work_graph *g = &d->graph;
	if (choice)
		work_graph_restore(g);
	if (!rules->seed_roots(d, choice))
		return false;
	work_graph_live(g, rules->data);
	if (!work_graph_bridge(g, rules->order))
		return rules->report_exhaustion(d);
	if (rules->combine_edges) {
		size_t live = 0;
		for (size_t i = 0; i < g->arc_count; ++i) {
			work_arc a = g->arcs[i];
			if (work_graph_active(g, a))
				g->arcs[live++] = a;
		}
		work_graph_reindex(g, rules->combine_edges(g->arcs, live));
	}
	if (!rules->prepare_storage(d, input->storage))
		return false;
	size_t prefix = g->arc_count;
	return work_graph_solve(d, input->keys, rules) && rules->stage_projection(d, choice, prefix);
}

/* Build one unseeded structure, validate once and accept every choice
 * or none. Release the graph with the domain on failure or after the
 * last use of the accepted order. */
static inline bool work_graph_compile(work_domain *d, const work_graph_input *input, const work_graph_rules *rules)
{
	work_graph *g       = &d->graph;
	size_t      choices = input->choices;
	assert(choices && (choices == 1 || (!rules->combine_edges && rules->discard_projection)));
	if (!work_graph_init(g, input->count, choices > 1))
		return rules->report_exhaustion(d);
	if (!rules->declare_dependencies(d, input->declarations))
		return false;
	if (rules->combine_edges)
		work_graph_reindex(g, rules->combine_edges(g->arcs, g->arc_count));
	if (!work_graph_order(g, input->keys, false))
		return rules->report_cycle(d, work_graph_cycle(g));
	if (choices > 1)
		work_graph_save(g);
	for (size_t i = 0; i < choices; ++i) {
		if (!work_graph_project(d, input, rules, i)) {
			while (i)
				rules->discard_projection(d, --i);
			return false;
		}
	}
	return true;
}

#endif
