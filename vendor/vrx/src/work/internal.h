#ifndef WORK_INTERNAL_H
#define WORK_INTERNAL_H

#include <vrx/vrx_work.h>
#include <stdint.h>
#include <stdlib.h>

typedef enum {
	WORK_STABLE,
	WORK_ADJACENT,
	WORK_BY_CLASS
} work_policy;

/* Private comparison, from the first safe order to the chosen order.
 * The existing rank and class arrays are borrowed. Count rank stores
 * in the merge passes separately from writing the chosen permutation. */
typedef struct {
	size_t steps, arcs, destinations;
	size_t regions, scored, comparisons, copies, committed, saved;
	size_t allocations, scratch_bytes;
} work_class_stats;

typedef struct {
	work_step step;
	size_t    incoming, outgoing, pending;
	bool      live, seen;
} work_node;

typedef struct {
	size_t   before, after;
	unsigned reasons;
	size_t   incoming, outgoing;
} work_arc;

typedef struct {
	const work_version *version;
	size_t              cell, writer, index;
	bool                guaranteed, needed;
} work_definition;

typedef struct {
	work_plan        plan;
	work_diagnostic  error;
	work_node       *nodes; /* Sorted by operation name. One-based adjacency links. */
	size_t           count, live_count;
	work_arc        *arcs;
	size_t           arc_count, arc_capacity;
	size_t          *order, *queue;
	work_definition *definitions;
	size_t           definition_count, definition_capacity;
} work_build;

static inline bool fail(work_build *g, work_status status, const char *message, work_id a, work_id b)
{
	g->error = (work_diagnostic){status, message, a, b, 0};
	return false;
}

static inline bool exhausted(work_build *g)
{
	return fail(g, WORK_EXHAUSTED, "storage or count exhausted", 0, 0);
}

static inline work_id name(const work_build *g, size_t i)
{
	return g->nodes[i].step.operation->id;
}

void  *work_grow(void *array, size_t *capacity, size_t width);
size_t work_lookup(const work_build *g, const work_version *version, size_t cell);
size_t work_find(const work_build *g, work_id id);
bool   work_link(work_build *g, size_t from, size_t to, unsigned reasons);
bool   work_project(work_build *g);
bool   work_schedule(work_build *g, bool live_only);
bool   work_store(work_build *g, work_binding binding);
void   work_lifetimes(work_build *g);
bool   work_safe_order(work_build *g);
bool   work_group(work_build *g, work_profile profile, work_policy policy, work_class_stats *stats);

/* WORK_BY_CLASS writes its counts to stats. Other policies ignore it. */
work_diagnostic work_compile_policy(const work_program *program, work_binding binding,
work_profile profile, work_policy policy, work_class_stats *stats, work_plan *plan);

#endif
