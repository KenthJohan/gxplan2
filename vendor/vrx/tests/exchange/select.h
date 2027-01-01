/* Included only by the private native selection build, after the
 * exchange scorer. The interval ends and packet validation belong to
 * VRX. Do not copy packet data or manufacture portable operations. */
typedef vrx_entry_t work_class_item;
typedef void        work_class_table; /* Keys live in the entries. */

/* Lexicographic extension of compatible() on admitted packets. The
 * high word is pipeline/material after unordered sorting. Frame owners
 * all precede resident IDs and bind the same physical payload. */
static inline int work_class_compare(const void *table, const vrx_entry_t *a, const vrx_entry_t *b)
{
	(void)table;
	const vrx_indexed_packet_t *x = vrx_payload(a->packet), *y = vrx_payload(b->packet);
	if ((a->key >> 32) != (b->key >> 32))
		return a->key < b->key ? -1 : 1;
	if (x->flags != y->flags)
		return x->flags < y->flags ? -1 : 1;
	if (!vrx_same_payload(x->instance_owner, y->instance_owner))
		return x->instance_owner < y->instance_owner ? -1 : 1;
#define ORDER(field)                            \
	if (x->geometry.field != y->geometry.field) \
	return x->geometry.field < y->geometry.field ? -1 : 1
	ORDER(vertices.buffer.id);
	ORDER(vertices.byte_offset);
	ORDER(vertices.byte_size);
	ORDER(indices.buffer.id);
	ORDER(indices.byte_offset);
	ORDER(indices.byte_size);
	ORDER(vertex_stride);
	ORDER(index_format);
	ORDER(count);
#undef ORDER
	return 0;
}

#include "../work/classes.h"

static bool select_interval(work_exchange_input *input, size_t n)
{
	size_t capacity = input->inputs->snapshot->device.max_instances;
	/* State-only proof plus production state order already groups
	 * every class. No other interval inherits this proof. */
	if (work_at_bound(n, capacity, 0) || input->phase->scratch[input->first].interval.state_batches)
		return true;
	vrx_entry_t *order     = work_exchange_at(input, 0);
	bool         certified = true, inverted = false;
	for (size_t i = 0; i < n; ++i) {
		const vrx_packet_t *packet = order[i].packet;
		if (packet->tag != VRX_INDEXED || (packet->flags & (VRX_PACKET_INDIRECT | VRX_PACKET_GENERATED))) {
			certified = false;
			break;
		}
		const vrx_indexed_packet_t *draw = vrx_payload(packet);
		if (draw->instance_count != 1 || !vrx_divisible(packet, draw)) {
			certified = false;
			break;
		}
		if (i && !inverted)
			inverted = work_class_compare(NULL, order + i - 1, order + i) > 0;
	}
	size_t      before;
	work_method method = work_select_interval(n, certified, inverted);
	if (method == WORK_TRY_EXCHANGE)
		return work_choose_exchange(input, n, &before);
	if (method == WORK_KEEP_ORDER)
		return true;
	if (work_exchange_score(input, 0, &before) != WORK_SCORED)
		return false;
	if (work_at_bound(n, capacity, before))
		return true;
	if (n > SIZE_MAX / sizeof(*order) / 2)
		return false;
	vrx_entry_t *scratch = malloc(2 * n * sizeof(*order));
	if (!scratch)
		return false;
	work_group_classes(order, NULL, n, capacity, before, scratch);
	free(scratch);
	return true;
}
