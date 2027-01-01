#ifndef WORK_TESTS_CHECK_H
#define WORK_TESTS_CHECK_H

#include "reference.h"
#include <vrx/vrx_work.h>

typedef struct {
	RefFunction kind;
	unsigned    parameter[REF_CELLS];
} Function;

typedef struct {
	int      label, local;
	unsigned constant;
} Payload;

typedef struct {
	RefTrace trace;
	unsigned cuts;
	bool     stale;
} Replay;

_Noreturn void failed(int line, const char *file, const char *test);
#define CHECK(test) ((test) ? (void)0 : failed(__LINE__, __FILE__, #test))

typedef enum {
	WORK_STABLE,
	WORK_ADJACENT,
	WORK_BY_CLASS,
	WORK_SELECT,
	WORK_POLICIES
} work_policy;

/* Observations only. Saved measures the class candidate even on a loss.
 * Committed counts ranks installed when that candidate wins. */
typedef struct {
	size_t steps, arcs, destinations;
	size_t order_checks, trials;
	size_t regions, scored, comparisons, copies, committed, saved;
	size_t allocations, scratch_bytes;
} work_policy_stats;

work_diagnostic compile_comparison(const work_program *program, work_binding binding,
work_profile profile, work_policy policy, work_policy_stats *stats, work_plan *plan);

Replay execute(const work_plan *plan);
bool   matches_storage(const work_plan *plan, const RefBinding *binding, const RefOrder *order);
void   check_large(void);

/* Owned by the case. Pointers into these declarations stay valid
 * through work_plan_fini. No plan is stored between policy calls. */
typedef struct {
	work_program   program;
	RefBinding     binding;
	RefProfile     profile;
	unsigned       entry[REF_VERSIONS][REF_CELLS];
	work_operation ops[REF_OPS];
	Function       fn[REF_OPS];
	Payload        payload[REF_OPS][REF_RECORDS];
	work_record    records[REF_OPS][REF_RECORDS];
	work_read      reads[REF_OPS][REF_RECORDS][REF_READS];
	work_write     writes[REF_OPS][REF_WRITES];
	work_output    outputs[REF_OUTPUTS];
	work_version   versions[REF_VERSIONS];
	RefEffect      events[REF_OPS][REF_EVENTS];
	work_pair      pairs[REF_OPS * REF_OPS];
	size_t         cells[1 << REF_CELLS][REF_CELLS];
	work_region    sets[1 << REF_CELLS];
	work_support   support[REF_OPS + 1];
} Input;

typedef struct {
	char     names[REF_OPS + 1];
	unsigned cuts;
} Schedule;

typedef struct {
	const RefOrder   *order;
	Schedule          partition;
	work_policy_stats stats;
	work_diagnostic   diagnostic;
} Choice;

/* The answer table is large. Initialize in place and keep the owner
 * stationary. A choice points only into its own table. */
typedef struct {
	Choice      choice[WORK_POLICIES];
	unsigned    live, required[REF_OPS + 1];
	size_t      sources, edges;
	unsigned    reasons[REF_OPS + 1][REF_OPS + 1];
	const char *title;
	unsigned    variant;
	Input       input;
	RefAnswers  answers;
} Comparison;

struct Case;

/* Call work_plan_fini on the returned plan before the next check. */
void      begin_comparison(Comparison *c, const char *title, unsigned variant, const struct Case *test);
work_plan check_policy(Comparison *c, work_policy policy);
void      check_grouping(Comparison *c);
unsigned  latest_cuts(const RefOrder *order);

#endif
