#pragma once
#include "../../src/rendering/compiler/plan.h"
#include "../../src/work/scheduling/order.h"

/* Read one fixed interval, with right zero for the original. The
 * search and walk both use local indices, even after a moving cut. */
typedef struct {
	const vrx_entry_t *entries;
	vrx_batch_limits_t limits;
	vrx_interval_t     interval;
} work_exchange_input;

bool score_interval(const work_exchange_input *view, size_t right, size_t *count);
