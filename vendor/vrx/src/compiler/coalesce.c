#include <stdlib.h>
#include "coalesce.h"
#include "../resources/upload.h"

bool vrx_coalesce_upload(vrx_t2cmd_upload_buffer_t *pending, const vrx_t2cmd_upload_buffer_t *next)
{
	vrx_buffer_slice_t       *a = &pending->destination;
	const vrx_buffer_slice_t *b = &next->destination;
	if (pending->source_generation != next->source_generation || a->buffer.id != b->buffer.id ||
	    !a->byte_size || !b->byte_size ||
	    ((pending->source_offset | a->byte_offset | a->byte_size | b->byte_size) & 3u) ||
	    (uint64_t)pending->source_offset + a->byte_size != next->source_offset ||
	    (uint64_t)a->byte_offset + a->byte_size != b->byte_offset ||
	    b->byte_size > UINT32_MAX - next->source_offset || b->byte_size > UINT32_MAX - b->byte_offset)
		return false;
	a->byte_size += b->byte_size;
	return true;
}

static inline vrx_t2cmd_upload_buffer_t physical_copy(const vrx_gring_allocator_t *ring, uint32_t index)
{
	const vrx_upload_plan_t    *plan = ring->uploads;
	const vrx_upload_request_t *r    = vrx_transfer_request(plan, index);
	return (vrx_t2cmd_upload_buffer_t){
	.op                = VRX_T2OP_UPLOAD_BUFFER,
	.source_offset     = r->source_offset,
	.source_generation = ring->generation,
	.destination       = {plan->buffers[r->arena], r->destination_offset, vrx_transfer_bytes(r->bytes)},
	};
}

bool vrx_next_upload(const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode,
uint32_t *cursor, vrx_t2cmd_upload_buffer_t *out)
{
	const vrx_upload_plan_t *plan   = ring->uploads;
	uint32_t                 end    = plan->used.count;
	uint32_t                 tables = end - plan->table_count;
	if (*cursor == end)
		return false;
	if (mode == VRX_COMPILE_REFERENCE) {
		*out = physical_copy(ring, (*cursor)++);
		return true;
	}

	bool individual = *cursor < tables;
	if (individual) {
		*out = physical_copy(ring, (*cursor)++);
		/* Check both addresses on each request outside the certified suffix. */
		while (*cursor < tables) {
			vrx_t2cmd_upload_buffer_t next = physical_copy(ring, *cursor);
			if (!vrx_coalesce_upload(out, &next))
				return true;
			++*cursor;
		}
	}
	if (tables < end) {
		/* Only the last claim can skip the individual checks. Its tables
		 * advance both heads by whole, unpadded records. */
		vrx_t2cmd_upload_buffer_t suffix = physical_copy(ring, tables);
		suffix.destination.byte_size     = plan->table_bytes;
		if (!individual)
			*out = suffix;
		else if (!vrx_coalesce_upload(out, &suffix))
			return true;
		*cursor = end;
	}
	return true;
}

static bool extend(vrx_scheduled_copy_t *first, const vrx_scheduled_copy_t *next)
{
	vrx_buffer_slice_t src = first->source, dst = first->destination;
	if (src.buffer.id != next->source.buffer.id || dst.buffer.id != next->destination.buffer.id ||
	    src.byte_offset + first->emitted_bytes != next->source.byte_offset ||
	    dst.byte_offset + first->emitted_bytes != next->destination.byte_offset)
		return false;
	/* Two disjoint moves within one buffer can overlap as a combined transfer. */
	uint32_t size = first->emitted_bytes + next->destination.byte_size;
	if (src.buffer.id == dst.buffer.id && src.byte_offset < dst.byte_offset + size &&
	    dst.byte_offset < src.byte_offset + size)
		return false;
	first->emitted_bytes = size;
	return true;
}

void vrx_plan_operations(vrx_upload_plan_t *plan, vrx_compile_mode_t mode)
{
	vrx_scheduled_copy_t *first = NULL;
	for (uint32_t i = 0; i < plan->operation_count; ++i) {
		vrx_operation_t *op = plan->operations + i;
		if (op->kind != VRX_WORK_COPY) {
			first = NULL;
			continue;
		}
		vrx_scheduled_copy_t *next = &op->copy;
		next->join_previous &= mode == VRX_COMPILE_OPTIMIZED;
		if (first && next->join_previous && extend(first, next))
			continue;
		first                = next;
		first->emitted_bytes = first->source.byte_size;
	}
}

bool vrx_plan_copies(vrx_copy_plan_t *copies, const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode)
{
	copies->count = 0;
	if (vrx_uploads_empty(ring->uploads))
		return true;
	uint32_t                  cursor = 0;
	vrx_t2cmd_upload_buffer_t copy;
	while (vrx_next_upload(ring, mode, &cursor, &copy)) {
		if (copies->count == copies->capacity) {
			size_t capacity = copies->capacity ? copies->capacity * 2 : 8;
			if (capacity > SIZE_MAX / sizeof(copy))
				return false;
			void *p = realloc(copies->commands, capacity * sizeof(copy));
			if (!p)
				return false;
			copies->commands = p;
			copies->capacity = capacity;
		}
		copies->commands[copies->count++] = copy;
	}
	return true;
}
