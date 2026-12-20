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

static bool extend(vrx_t2cmd_copy_buffer_t *pending, const vrx_scheduled_copy_t *next)
{
	vrx_buffer_slice_t *dst = &pending->destination;
	if (pending->source.id != next->source.buffer.id || dst->buffer.id != next->destination.buffer.id ||
	    pending->source_offset + dst->byte_size != next->source.byte_offset ||
	    dst->byte_offset + dst->byte_size != next->destination.byte_offset)
		return false;
	/* Individually disjoint moves within one buffer can overlap as a
	 * combined transfer. That would also violate copy RAW or WAR order. */
	uint32_t size = dst->byte_size + next->destination.byte_size;
	if (pending->source.id == dst->buffer.id && pending->source_offset < dst->byte_offset + size &&
	    dst->byte_offset < pending->source_offset + size)
		return false;
	dst->byte_size = size;
	return true;
}

static bool device_copies(vrx_copy_plan_t *copies, const vrx_upload_plan_t *plan, vrx_compile_mode_t mode)
{
	if (plan->scheduled_count > copies->device_capacity) {
		vrx_device_copy_t *p = realloc(copies->device, plan->scheduled_count * sizeof(*p));
		if (!p)
			return false;
		copies->device          = p;
		copies->device_capacity = plan->scheduled_count;
	}
	for (uint32_t i = 0; i < plan->scheduled_count; ++i) {
		const vrx_scheduled_copy_t *next = plan->scheduled + i;
		if (mode == VRX_COMPILE_OPTIMIZED && next->join_previous && extend(&copies->device[copies->device_count - 1].command, next))
			continue;
		copies->device[copies->device_count++] = (vrx_device_copy_t){
		{VRX_T2OP_COPY_BUFFER, next->source.byte_offset, next->source.buffer, next->destination}, next->after_passes};
	}
	return true;
}

bool vrx_plan_copies(vrx_copy_plan_t *copies, const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode)
{
	copies->count        = 0;
	copies->device_count = 0;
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
	return !ring->uploads->scheduled_count || device_copies(copies, ring->uploads, mode);
}
