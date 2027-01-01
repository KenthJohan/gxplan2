#ifndef WORK_INTERNAL_H
#define WORK_INTERNAL_H

#include <vrx/vrx_work.h>
#include <stdint.h>
#include <stdlib.h>
#include "order.h"

typedef struct {
	work_step step;
	size_t    incoming, outgoing;
	union {
		size_t pending; /* Graph ordering and cycle diagnosis. */
		size_t region;  /* After storage, only for the private movement proof. */
	};
	bool live, seen;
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
	work_plan       plan;
	work_diagnostic error;
	work_node      *nodes; /* Sorted by operation name. One-based adjacency links. */
	size_t          count, live_count;
	work_arc       *arcs;
	size_t          arc_count, arc_capacity;
	size_t         *order;
	union {
		size_t *queue;   /* Ready heap until the last storage retry. */
		size_t *classes; /* Executor classes by rank through emission. */
	};
	size_t           initial_batches;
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

static inline bool work_same_location(work_location a, work_location b)
{
	return a.allocation == b.allocation && a.offset == b.offset;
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
void   work_lifetimes(work_build *g, size_t right);
bool   work_safe_order(work_build *g, size_t right);

/* Preparation fixes order, classes and initial_batches. Trials borrow
 * first/last in sources as scratch. Finish installs the winning exchange,
 * restores lifetimes and emits once. Pass NULL on failure to discard. */
typedef enum {
	INITIAL,
	TRIAL,
	EMIT
} partition_pass;

bool            work_prepare(work_build *g, const work_program *program, work_binding binding, work_profile profile);
bool            work_partition(work_build *g, work_profile profile, partition_pass pass, size_t right, size_t *batches);
bool            work_exchange(work_build *g, work_profile profile, work_choice *choice);
work_diagnostic work_finish(work_build *g, work_profile profile, const work_choice *choice, work_plan *plan);

#endif
