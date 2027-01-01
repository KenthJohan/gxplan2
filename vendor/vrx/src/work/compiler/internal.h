#ifndef WORK_COMPILER_INTERNAL_H
#define WORK_COMPILER_INTERNAL_H

#include <vrx/vrx_work.h>
#include <stdint.h>
#include <stdlib.h>
#include "../scheduling/order.h"

typedef size_t work_index;
#include "../graph/state.h"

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

static inline bool report_exhaustion(work_build *g)
{
	return fail(g, WORK_EXHAUSTED, "storage or count exhausted", 0, 0);
}

static inline bool work_same_location(work_location a, work_location b)
{
	return a.allocation == b.allocation && a.offset == b.offset;
}

static inline work_id operation_id_at_rank(const work_build *g, size_t i)
{
	return g->steps[i].operation->id;
}

size_t       work_find_cell_definition(const work_build *g, const work_version *version, size_t cell);
size_t       work_find_operation_rank(const work_build *g, work_id id);
bool         work_declare_dependencies(work_build *g, const work_program *program);
bool         work_bind_live_cells(work_build *g, work_binding binding);
work_verdict work_assess_storage_order(work_build *g, work_constraint *first, work_constraint *other);
bool         work_add_storage_constraint(work_build *g, work_constraint direction);
bool         work_report_storage_cycle(work_build *g, work_constraint direction);
void         work_lifetimes(work_build *g, size_t right);
bool         work_safe_order(work_build *g, size_t right);

/* Preparation fixes order, classes and initial_batches. Trials borrow
 * first/last in sources as scratch. Finish installs the winning exchange,
 * restores lifetimes and emits once. Pass NULL on failure to discard. */
typedef enum {
	INITIAL,
	TRIAL,
	EMIT
} partition_pass;

bool            work_prepare_schedule(work_build *g, const work_program *program, work_binding binding, work_profile profile);
bool            work_score_initial(work_build *g, work_profile profile);
bool            work_partition(work_build *g, work_profile profile, partition_pass pass, size_t right, size_t *batches);
bool            work_exchange(work_build *g, work_profile profile, work_choice *choice);
work_diagnostic work_finish(work_build *g, work_profile profile, const work_choice *choice, work_plan *plan);

#endif
