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
	RefProgram program;
	RefBinding binding;
	RefProfile profile;
} Case;

typedef struct {
	RefTrace trace;
	unsigned cuts;
	bool     stale;
} Replay;

void failed(int line, const char *file, const char *test);
#define CHECK(test)                            \
	do {                                       \
		if (!(test))                           \
			failed(__LINE__, __FILE__, #test); \
	} while (0)

typedef enum {
	WORK_STABLE,
	WORK_ADJACENT,
	WORK_BY_CLASS,
	WORK_SELECT,
	WORK_POLICIES
} work_policy;

/* Private comparison, from the first safe order to the chosen order.
 * The existing rank and class arrays are borrowed. Count rank stores
 * in the merge passes separately from committing a class candidate.
 * Exchange trials may compete with that candidate on mixed inputs. */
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

/* The fixed-order comparison borrows this compiler input and result
 * until the next compilation. The reference owns all cut masks. */
typedef struct {
	const work_program *program;
	const work_plan    *plan;
	const RefAnswers   *answers;
	work_diagnostic     diagnostic;
} Fixed;

Fixed    compile_fixed(const Case *test, unsigned number);
unsigned latest_cuts(const RefOrder *order);
void     check_grouping(void);

#endif
