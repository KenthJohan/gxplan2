#include "score.h"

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

#include "../../src/rendering/compiler/batch.h"

bool score_interval(const work_exchange_input *view, size_t right, size_t *count)
{
	batch_order  order = {view->entries, right};
	batch_output trial = {0};
	if (!vrx_batch_interval(view->limits, &order, 0, view->interval, &trial))
		return false;
	*count = trial.count;
	return true;
}
