#ifndef WORK_INTERNAL_H
#define WORK_INTERNAL_H

#include <vrx/vrx_work.h>
#include <stdint.h>
#include <stdlib.h>
#include "order.h"

typedef size_t work_index;
#include "graph_state.h"

/* Stable name rank is the index in the sorted operation table. */
typedef work_arc         work_edge;
typedef const work_step *work_keys;

static inline work_index work_graph_key(work_keys keys, work_index i)
{
	(void)keys;
	return i;
}

#include "graph.h"

typedef struct {
	const work_version *version;
	size_t              cell, writer, index;
	bool                guaranteed, needed;
} work_definition;

typedef struct {
	work_plan        plan;
	work_diagnostic  error;
	work_graph       graph;
	work_step       *steps;   /* Sorted by operation name. */
	size_t          *classes; /* Borrows the queue after the final storage retry. */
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
	return g->steps[i].operation->id;
}

size_t work_lookup(const work_build *g, const work_version *version, size_t cell);
size_t work_find(const work_build *g, work_id id);
bool   work_project(work_build *g);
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
