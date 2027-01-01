#include "../../src/compiler/plan.h"
#include <stdlib.h>

/* Read one fixed interval, with right zero for the original. The
 * search and walk both use local indices, even after a moving cut. */
typedef struct {
	const vrx_entry_t *entries;
	vrx_batch_limits_t limits;
	vrx_interval_t     interval;
} work_exchange_input;

#include "../../src/work/exchange.h"

typedef struct {
	const vrx_entry_t *entries;
	size_t             right;
} batch_order;

typedef struct {
	size_t   count;
	uint32_t table_bytes;
} batch_output;

static inline const vrx_entry_t *batch_entry(const batch_order *order, uint32_t i)
{
	return order->entries + work_position(i, order->right);
}

static inline bool take_batch(batch_output *out, const vrx_packet_t *packet, vrx_batch_t batch)
{
	(void)packet;
	(void)batch;
	++out->count;
	return true;
}

#include "../../src/compiler/batch.h"

static inline work_score work_exchange_score(const work_exchange_input *view, size_t right, size_t *count)
{
	batch_order  order = {view->entries, right};
	batch_output trial = {0};
	if (!vrx_walk_batches(view->limits, &order, 0, view->interval, &trial))
		return WORK_SCORE_ERROR;
	*count = trial.count;
	return WORK_SCORED;
}

static bool exchange_interval(const work_exchange_input *view, vrx_entry_t *order, size_t before)
{
	work_choice choice;
	if (!work_choose_exchange(view, view->interval.end, before, &choice))
		return false;
	if (choice.right) {
		vrx_entry_t *pair = order + choice.right - 1;
		vrx_entry_t  left = pair[0];
		pair[0]           = pair[1];
		pair[1]           = left;
	}
	return true;
}

#ifdef VRX_TEST_SELECT
#include "select.h"
#else
static bool select_interval(const work_exchange_input *view, vrx_entry_t *order)
{
	size_t before;
	return work_exchange_score(view, 0, &before) == WORK_SCORED && exchange_interval(view, order, before);
}
#endif

/* Only the private links interpose at the phase boundary. Every build
 * emits with the same production object after all choices succeed. */
bool __real_vrx_batch_phase(vrx_phase_plan_t *phase, vrx_batch_limits_t limits);
bool __wrap_vrx_batch_phase(vrx_phase_plan_t *phase, vrx_batch_limits_t limits)
{
	if (limits.combine && phase->order == VRX_PHASE_UNORDERED) {
		for (uint32_t first = 0; first < phase->count;) {
			vrx_interval_t interval = phase->scratch[first].interval;
			uint32_t       n        = interval.end - first;
			if (n > 1) {
				vrx_entry_t        *order = phase->entries + first;
				work_exchange_input view  = {order, limits, {n, interval.state_batches}};
				if (!select_interval(&view, order))
					return false;
			}
			first = interval.end;
		}
	}
	return __real_vrx_batch_phase(phase, limits);
}
