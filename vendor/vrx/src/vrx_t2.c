#include "vrx/vrx_t2.h"
#include "vrx/vrx_gcmd.h"
#include "resources/registry.h"
#include "compiler/coalesce.h"
#include "vrx/vrx_gring.h"
#include "compiler/schedule.h"
#include <SDL3/SDL_timer.h>
#include <stdlib.h>
#include <string.h>

size_t vrx_t2_op_size(uint32_t op)
{
	switch (op) {
	case VRX_T2OP_BEGIN_COPY_PASS:
	case VRX_T2OP_END_COPY_PASS:
	case VRX_T2OP_END_RENDER_PASS:
		return sizeof(vrx_t2cmd_op_t);
	case VRX_T2OP_BEGIN_RENDER_PASS:
		return sizeof(vrx_t2cmd_render_pass_t);
	case VRX_T2OP_UPLOAD_BUFFER:
		return sizeof(vrx_t2cmd_upload_buffer_t);
	case VRX_T2OP_BIND_PIPELINE:
	case VRX_T2OP_BIND_MATERIAL:
		return sizeof(vrx_t2cmd_bind_handle_t);
	case VRX_T2OP_BIND_VERTEX_BUFFER:
	case VRX_T2OP_BIND_INDEX_BUFFER:
		return sizeof(vrx_t2cmd_bind_buffer_t);
	case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
	case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER:
		return sizeof(vrx_t2cmd_bind_storage_t);
	case VRX_T2OP_PUSH_MODEL_MATRIX:
		return sizeof(vrx_t2cmd_model_matrix_t);
	case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET:
		return sizeof(vrx_t2cmd_instance_index_offset_t);
	case VRX_T2OP_DRAW_INDEXED:
	case VRX_T2OP_DRAW_ARRAY:
		return sizeof(vrx_t2cmd_draw_t);
	default:
		return 0;
	}
}

struct vrx_t2_batch {
	uint32_t end;
	uint32_t instances;
};

void vrx_t2cmd_list_init(vrx_t2cmd_list_t *list)
{
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_free(vrx_t2cmd_list_t *list)
{
	free((void *)list->buffer);
	free(list->batches);
	vrx_schedule_free(list->schedule);
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list)
{
	list->head          = 0;
	list->ring          = NULL;
	list->generation    = 0;
	list->staging_size  = 0;
	list->plan_revision = 0;
	list->stats         = (vrx_compile_stats_t){0};
}

static bool emit(vrx_t2cmd_list_t *list, const void *cmd, size_t size)
{
	if (size > SIZE_MAX - list->head)
		return false;
	size_t required = list->head + size;
	if (required > list->capacity) {
		size_t capacity = list->capacity ? list->capacity : 256;
		while (capacity < required) {
			if (capacity > SIZE_MAX / 2) {
				capacity = required;
				break;
			}
			capacity *= 2;
		}
		uint8_t *buffer = realloc((void *)list->buffer, capacity);
		if (!buffer)
			return false;
		list->buffer   = buffer;
		list->capacity = capacity;
	}
	memcpy((uint8_t *)list->buffer + list->head, cmd, size);
	list->head = required;
	return true;
}

static bool emit_op(vrx_t2cmd_list_t *list, vrx_t2op_t op)
{
	vrx_t2cmd_op_t cmd = {(uint32_t)op};
	return emit(list, &cmd, sizeof(cmd));
}

static bool emit_handle(vrx_t2cmd_list_t *list, vrx_t2op_t op, uint32_t handle)
{
	vrx_t2cmd_bind_handle_t cmd = {(uint32_t)op, handle};
	return emit(list, &cmd, sizeof(cmd));
}

static bool emit_buffer(vrx_t2cmd_list_t *list, vrx_t2op_t op, vrx_buffer_slice_t slice, uint32_t element_size)
{
	vrx_t2cmd_bind_buffer_t cmd = {(uint32_t)op, element_size, slice};
	return emit(list, &cmd, sizeof(cmd));
}

static bool validate_draws(const vrx_schedule_t *s, const vrx_recording_t *r)
{
	const vrx_transforms_t *transforms = r->transforms;
	for (size_t i = 0; i < s->count; ++i) {
		const vrx_packet_t *entry = s->entries[i].packet;
		if (entry->tag == VRX_INDEXED) {
			const vrx_gcmd_indexed_t *cmd      = vrx_payload(entry);
			vrx_buffer_slice_t        matrices = cmd->transforms;
			if (!cmd->instance_count || (cmd->flags & ~VRX_GCMD_INDEXED_BATCHABLE) ||
			    !vrx_registry_geometry(r->resources, &cmd->geometry, true) ||
			    !vrx_registry_storage(r->resources, matrices) ||
			    matrices.byte_offset % VRX_TRANSFORM_BYTES || matrices.byte_size % VRX_TRANSFORM_BYTES ||
			    cmd->instance_count > matrices.byte_size / VRX_TRANSFORM_BYTES ||
			    !vrx_transforms_valid(transforms, matrices.byte_offset / VRX_TRANSFORM_BYTES, matrices.byte_size / VRX_TRANSFORM_BYTES))
				return false;
		} else {
			const vrx_gcmd_array_t *cmd = vrx_payload(entry);
			if (!cmd->instance_count || !vrx_registry_geometry(r->resources, &cmd->geometry, false))
				return false;
		}
	}
	return true;
}

static bool vrx_t2cmd_same_batch(vrx_entry_t first_entry, const vrx_gcmd_indexed_t *first, vrx_entry_t next_entry)
{
	const vrx_packet_t *a_packet = first_entry.packet, *b_packet = next_entry.packet;
	if (b_packet->tag != VRX_INDEXED || a_packet->phase != b_packet->phase ||
	    first_entry.interval != next_entry.interval || a_packet->pipeline != b_packet->pipeline ||
	    a_packet->material != b_packet->material)
		return false;
	const vrx_gcmd_indexed_t *next = vrx_payload(b_packet);
	const vrx_geometry_t     *a = &first->geometry, *b = &next->geometry;
	return (next->flags & VRX_GCMD_INDEXED_BATCHABLE) &&
	       a->vertices.buffer.id == b->vertices.buffer.id && a->vertices.byte_offset == b->vertices.byte_offset &&
	       a->vertices.byte_size == b->vertices.byte_size && a->vertex_stride == b->vertex_stride &&
	       a->indices.buffer.id == b->indices.buffer.id && a->indices.byte_offset == b->indices.byte_offset &&
	       a->indices.byte_size == b->indices.byte_size && a->index_format == b->index_format && a->count == b->count;
}

/* Time the whole scan once, avoiding a pair of clock reads per input. */
static bool form_batches(vrx_t2cmd_list_t *list, const vrx_schedule_t *s, size_t *count)
{
	if (s->count > list->batch_capacity) {
		vrx_t2_batch_t *records = realloc(list->batches, s->count * sizeof(*records));
		if (!records)
			return false;
		list->batches        = records;
		list->batch_capacity = s->count;
	}
	for (size_t i = 0; i < s->count;) {
		vrx_entry_t entry = s->entries[i++];
		if (entry.packet->tag != VRX_INDEXED)
			continue;
		const vrx_gcmd_indexed_t *cmd = vrx_payload(entry.packet);
		if (!(cmd->flags & VRX_GCMD_INDEXED_BATCHABLE))
			continue;
		size_t   first     = i;
		uint32_t instances = cmd->instance_count;
		while (i < s->count && vrx_t2cmd_same_batch(entry, cmd, s->entries[i])) {
			const vrx_gcmd_indexed_t *next = vrx_payload(s->entries[i++].packet);
			if (next->instance_count > UINT32_MAX - instances)
				return false;
			instances += next->instance_count;
		}
		list->batches[(*count)++] = (vrx_t2_batch_t){(uint32_t)i, instances};
		list->stats.batches += i > first;
	}
	return true;
}

/* The batch scan records only explicitly batchable runs. Unmarked draws
 * and reference mode each consume one input and one generated table. */
static vrx_t2_batch_t indexed_batch(const vrx_t2cmd_list_t *list, vrx_compile_mode_t mode,
const vrx_gcmd_indexed_t *cmd, size_t i, size_t *batch_index)
{
	if (mode == VRX_COMPILE_OPTIMIZED && (cmd->flags & VRX_GCMD_INDEXED_BATCHABLE))
		return list->batches[(*batch_index)++];
	return (vrx_t2_batch_t){(uint32_t)i + 1, cmd->instance_count};
}

static bool gather_instances(const vrx_t2cmd_list_t *list, const vrx_schedule_t *s,
vrx_gring_allocator_t *ring, vrx_compile_mode_t mode)
{
	size_t batch_index = 0;
	for (size_t i = 0; i < s->count;) {
		const vrx_packet_t *entry = s->entries[i].packet;
		if (entry->tag != VRX_INDEXED) {
			++i;
			continue;
		}
		const vrx_gcmd_indexed_t *cmd   = vrx_payload(entry);
		vrx_t2_batch_t            batch = indexed_batch(list, mode, cmd, i, &batch_index);
		vrx_gring_slice_t         table;
		if (batch.instances > UINT32_MAX / sizeof(vrx_t2_instance_index_t) ||
		    !vrx_reserve_instances(ring, batch.instances * sizeof(vrx_t2_instance_index_t), &table))
			return false;
		vrx_t2_instance_index_t *indices = table.cpu_ptr;
		for (; i < batch.end; ++i) {
			const vrx_gcmd_indexed_t *input = vrx_payload(s->entries[i].packet);
			uint32_t                  first = input->transforms.byte_offset / VRX_TRANSFORM_BYTES;
			for (uint32_t j = 0; j < input->instance_count; ++j)
				*indices++ = (vrx_t2_instance_index_t){.index = first + j};
		}
	}
	return true;
}

static bool emit_uploads(vrx_t2cmd_list_t *list, const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode)
{
	if (!ring->uploads->used.count)
		return true;
	if (!emit_op(list, VRX_T2OP_BEGIN_COPY_PASS))
		return false;
	uint32_t                  cursor = 0;
	vrx_t2cmd_upload_buffer_t copy;
	while (vrx_next_upload(ring, mode, &cursor, &copy)) {
		if (!emit(list, &copy, sizeof(copy)))
			return false;
		++list->stats.emitted_copies;
		list->stats.transferred_bytes += copy.destination.byte_size;
	}
	return emit_op(list, VRX_T2OP_END_COPY_PASS);
}

bool vrx_frame_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode)
{
	if (!list)
		return false;
	uint64_t start = SDL_GetTicksNS();
	vrx_t2cmd_list_clear(list);
	if ((mode != VRX_COMPILE_OPTIMIZED && mode != VRX_COMPILE_REFERENCE) ||
	    !frame || !frame->recording || !frame->recording->generation)
		return false;
	const vrx_recording_t *r    = frame->recording;
	vrx_gring_allocator_t *ring = r->transforms->ring;
	if (!vrx_registry_active(r->resources, ring, r->generation) || !ring->mapped_base)
		return false;
	vrx_upload_plan_t *plan  = ring->uploads;
	bool               draws = false;
	for (size_t i = 0; i < r->limits.workers; ++i)
		draws |= r->workers[i].count != 0;
	vrx_uploads_prepare(plan, draws);
	if (!vrx_schedule_build(list, r) || !validate_draws(list->schedule, r))
		goto fail;
	const vrx_schedule_t *s           = list->schedule;
	vrx_compile_stats_t  *stats       = &list->stats;
	size_t                batch_count = 0, batch_index = 0;
	if (mode == VRX_COMPILE_OPTIMIZED && s->count) {
		uint64_t batch_start = SDL_GetTicksNS();
		if (!form_batches(list, s, &batch_count))
			goto fail;
		stats->batch_ns = SDL_GetTicksNS() - batch_start;
		stats->peak_bytes += batch_count * sizeof(*list->batches);
	}
	if (!gather_instances(list, s, ring, mode) || !vrx_uploads_freeze(plan) ||
	    !emit_uploads(list, ring, mode))
		goto fail;
	uint32_t table_index = plan->producers.count;
	for (uint32_t p = 0; p < r->pass_count; ++p) {
		const vrx_pass_t       *pass  = r->passes + p;
		vrx_t2cmd_render_pass_t begin = {VRX_T2OP_BEGIN_RENDER_PASS, pass->color};
		if (!emit(list, &begin, sizeof(begin)))
			goto fail;
		int    active_pipeline = -1, active_material = -1, active_layout = -1;
		size_t end = s->offsets[pass->first_phase + pass->phase_count];
		for (size_t i = s->offsets[pass->first_phase]; i < end;) {
			const vrx_packet_t *entry    = s->entries[i].packet;
			int                 pipeline = entry->pipeline, material = entry->material;
			if (pipeline != active_pipeline || entry->tag != active_layout) {
				active_layout = entry->tag;
				if (!emit_handle(list, VRX_T2OP_BIND_PIPELINE, (uint32_t)pipeline))
					goto fail;
				++stats->pipeline_changes;
				active_pipeline = pipeline;
				active_material = -1;
			}
			if (material != active_material) {
				if (!emit_handle(list, VRX_T2OP_BIND_MATERIAL, (uint32_t)material))
					goto fail;
				++stats->material_changes;
				active_material = material;
			}
			vrx_t2cmd_model_matrix_t matrix = {.op = VRX_T2OP_PUSH_MODEL_MATRIX};
			vrx_t2cmd_draw_t         draw;
			if (entry->tag == VRX_INDEXED) {
				const vrx_gcmd_indexed_t   *cmd       = vrx_payload(entry);
				vrx_t2_batch_t              batch     = indexed_batch(list, mode, cmd, i, &batch_index);
				const vrx_upload_request_t *table     = &plan->requests[table_index++];
				uint32_t                    list_base = table->destination_offset / sizeof(vrx_t2_instance_index_t);
				draw                                  = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_INDEXED, cmd->geometry.count, batch.instances};
				vrx_buffer_handle_t storage           = cmd->transforms.buffer;
				if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->geometry.vertices, cmd->geometry.vertex_stride) ||
				    !emit(list, &(vrx_t2cmd_bind_storage_t){VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER, 0, storage}, sizeof(vrx_t2cmd_bind_storage_t)) ||
				    !emit(list, &(vrx_t2cmd_bind_storage_t){VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER, 1, storage}, sizeof(vrx_t2cmd_bind_storage_t)) ||
				    !emit(list, &(vrx_t2cmd_instance_index_offset_t){VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET, list_base},
				    sizeof(vrx_t2cmd_instance_index_offset_t)) ||
				    !emit_buffer(list, VRX_T2OP_BIND_INDEX_BUFFER, cmd->geometry.indices, cmd->geometry.index_format))
					goto fail;
				stats->buffer_changes += 4;
				i = batch.end;
			} else if (entry->tag == VRX_ARRAY) {
				const vrx_gcmd_array_t *cmd = vrx_payload(entry);
				memcpy(matrix.matrix, cmd->model_matrix, sizeof(matrix.matrix));
				draw = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_ARRAY, cmd->geometry.count, cmd->instance_count};
				if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->geometry.vertices, cmd->geometry.vertex_stride) ||
				    !emit(list, &matrix, sizeof(matrix)))
					goto fail;
				++stats->buffer_changes;
				++i;
			} else {
				goto fail;
			}
			++stats->emitted_draws;
			stats->instances += draw.instance_count;
			if (!emit(list, &draw, sizeof(draw)))
				goto fail;
		}
		if (!emit_op(list, VRX_T2OP_END_RENDER_PASS))
			goto fail;
	}
	list->ring          = ring;
	list->generation    = ring->generation;
	list->staging_size  = plan->used.staging;
	list->plan_revision = plan->revision;
	vrx_gring_get_usage(ring, &stats->requested_copies, &stats->useful_bytes);
	stats->peak_bytes += vrx_uploads_working_bytes(plan);
	stats->peak_bytes += r->transforms->capacity;
	stats->peak_bytes += list->head;
	stats->compile_ns = SDL_GetTicksNS() - start;
	return true;
fail:
	vrx_uploads_rollback(plan);
	vrx_t2cmd_list_clear(list);
	return false;
}
