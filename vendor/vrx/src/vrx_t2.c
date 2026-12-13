#include "vrx/vrx_t2.h"
#include "vrx/vrx_gcmd.h"
#include "resources/registry.h"
#include "compiler/coalesce.h"
#include "vrx/vrx_gring.h"
#include "vrx/vrx_key.h"
#include <SDL3/SDL_timer.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>

size_t vrx_t2_op_size(uint32_t op)
{
	switch (op) {
	case VRX_T2OP_BEGIN_COPY_PASS:
	case VRX_T2OP_END_COPY_PASS:
	case VRX_T2OP_BEGIN_RENDER_PASS:
	case VRX_T2OP_END_RENDER_PASS:
		return sizeof(vrx_t2cmd_op_t);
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
	free(list->buffer);
	free(list->batches);
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list)
{
	list->head = 0;
	list->ring = NULL;
	list->generation = 0;
	list->staging_size = 0;
	list->plan_revision = 0;
	list->stats = (vrx_compile_stats_t){0};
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
		uint8_t *buffer = realloc(list->buffer, capacity);
		if (!buffer)
			return false;
		list->buffer   = buffer;
		list->capacity = capacity;
	}
	memcpy(list->buffer + list->head, cmd, size);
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

static bool vrx_t2cmd_validate_stream(const vrx_stream_t *stream, const vrx_transforms_t *transforms)
{
	if (!stream->buckets || !stream->sorted || !stream->sorted_valid ||
	    stream->sorted_count > stream->sorted_cap)
		return false;
	size_t total = 0;
	for (size_t i = 0; i < stream->num_threads; ++i) {
		const vrx_tbucket_t *bucket = &stream->buckets[i];
		if (bucket->count > bucket->capacity || bucket->count > stream->sorted_cap - total)
			return false;
		total += bucket->count;
	}
	if (total != stream->sorted_count)
		return false;
	for (size_t i = 0; i < stream->sorted_count; ++i) {
		vrx_sortentry_t entry = stream->sorted[i];
		if (entry.thread_id >= stream->num_threads)
			return false;
		if (i) {
			uint64_t prev = stream->sorted[i - 1].key;
			if (stream->ranked ? VRX_KEY_RANKED(prev) >= VRX_KEY_RANKED(entry.key) : prev > entry.key)
				return false;
		}
		size_t payload_size, payload_align;
		switch (entry.tag) {
		case VRX_GCMD_TAG_INDEXED:
			payload_size  = sizeof(vrx_gcmd_indexed_t);
			payload_align = alignof(vrx_gcmd_indexed_t);
			break;
		case VRX_GCMD_TAG_ARRAY:
			payload_size  = sizeof(vrx_gcmd_array_t);
			payload_align = alignof(vrx_gcmd_array_t);
			break;
		default:
			return false;
		}
		const vrx_arena_t *arena = &stream->buckets[entry.thread_id].arena;
		if (!arena->buffer || arena->head > arena->capacity || entry.payload_offset % payload_align ||
		    entry.payload_offset > arena->head || payload_size > arena->head - entry.payload_offset)
			return false;
		if (entry.tag == VRX_GCMD_TAG_INDEXED) {
			const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
			vrx_buffer_slice_t matrices = cmd->transforms;
			if (!transforms || !cmd->instance_count || (cmd->flags & ~VRX_GCMD_INDEXED_BATCHABLE) ||
			    !vrx_registry_geometry(stream->resources, &cmd->geometry, true) ||
			    !vrx_registry_storage(stream->resources, matrices) ||
			    matrices.byte_offset % VRX_TRANSFORM_BYTES || matrices.byte_size % VRX_TRANSFORM_BYTES ||
			    cmd->instance_count > matrices.byte_size / VRX_TRANSFORM_BYTES ||
			    !vrx_transforms_valid(transforms, matrices.byte_offset / VRX_TRANSFORM_BYTES, matrices.byte_size / VRX_TRANSFORM_BYTES))
				return false;
		} else {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			if (!cmd->instance_count || !vrx_registry_geometry(stream->resources, &cmd->geometry, false))
				return false;
		}
	}
	return true;
}

static bool vrx_t2cmd_same_batch(const vrx_stream_t *stream, vrx_sortentry_t first_entry,
    const vrx_gcmd_indexed_t *first, vrx_sortentry_t next_entry)
{
	if (next_entry.tag != VRX_GCMD_TAG_INDEXED ||
	    VRX_KEY_GET_PASS(first_entry.key) != VRX_KEY_GET_PASS(next_entry.key) ||
	    VRX_KEY_GET_PIPE(first_entry.key) != VRX_KEY_GET_PIPE(next_entry.key) ||
	    VRX_KEY_GET_MATERIAL(first_entry.key) != VRX_KEY_GET_MATERIAL(next_entry.key))
		return false;
	const vrx_gcmd_indexed_t *next = vrx_stream_payload(stream, next_entry);
	const vrx_geometry_t *a = &first->geometry, *b = &next->geometry;
	return (next->flags & VRX_GCMD_INDEXED_BATCHABLE) &&
	    a->vertices.buffer.id == b->vertices.buffer.id && a->vertices.byte_offset == b->vertices.byte_offset &&
	    a->vertices.byte_size == b->vertices.byte_size && a->vertex_stride == b->vertex_stride &&
	    a->indices.buffer.id == b->indices.buffer.id && a->indices.byte_offset == b->indices.byte_offset &&
	    a->indices.byte_size == b->indices.byte_size && a->index_format == b->index_format && a->count == b->count;
}

/* Time the whole scan once, avoiding a pair of clock reads per input. */
static bool form_batches(vrx_t2cmd_list_t *list, const vrx_stream_t *stream, size_t *count)
{
	if (stream->sorted_count > list->batch_capacity) {
		vrx_t2_batch_t *records = realloc(list->batches, stream->sorted_count * sizeof(*records));
		if (!records)
			return false;
		list->batches = records;
		list->batch_capacity = stream->sorted_count;
	}
	for (size_t i = 0; i < stream->sorted_count;) {
		vrx_sortentry_t entry = stream->sorted[i++];
		if (entry.tag != VRX_GCMD_TAG_INDEXED)
			continue;
		const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
		if (!(cmd->flags & VRX_GCMD_INDEXED_BATCHABLE))
			continue;
		size_t first = i;
		uint32_t instances = cmd->instance_count;
		while (i < stream->sorted_count && vrx_t2cmd_same_batch(stream, entry, cmd, stream->sorted[i])) {
			const vrx_gcmd_indexed_t *next = vrx_stream_payload(stream, stream->sorted[i++]);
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

static bool gather_instances(const vrx_t2cmd_list_t *list, const vrx_stream_t *stream,
vrx_gring_allocator_t *ring, vrx_compile_mode_t mode)
{
	size_t batch_index = 0;
	for (size_t i = 0; i < stream->sorted_count;) {
		vrx_sortentry_t entry = stream->sorted[i];
		if (entry.tag != VRX_GCMD_TAG_INDEXED) {
			++i;
			continue;
		}
		const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
		vrx_t2_batch_t batch = indexed_batch(list, mode, cmd, i, &batch_index);
		vrx_gring_slice_t table;
		if (batch.instances > UINT32_MAX / sizeof(vrx_t2_instance_index_t) ||
		    !vrx_gring_alloc(ring, VRX_BUFFER_STORAGE, batch.instances * sizeof(vrx_t2_instance_index_t), 16, &table))
			return false;
		vrx_t2_instance_index_t *indices = table.cpu_ptr;
		for (; i < batch.end; ++i) {
			const vrx_gcmd_indexed_t *input = vrx_stream_payload(stream, stream->sorted[i]);
			uint32_t first = input->transforms.byte_offset / VRX_TRANSFORM_BYTES;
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
	uint32_t cursor = 0;
	vrx_t2cmd_upload_buffer_t copy;
	while (vrx_next_upload(ring, mode, &cursor, &copy)) {
		if (!emit(list, &copy, sizeof(copy)))
			return false;
		++list->stats.emitted_copies;
		list->stats.transferred_bytes += copy.destination.byte_size;
	}
	return emit_op(list, VRX_T2OP_END_COPY_PASS);
}

bool vrx_t2cmd_compile(vrx_t2cmd_list_t *list, const vrx_stream_t *stream,
    vrx_gring_allocator_t *ring, vrx_transforms_t *transforms, vrx_compile_mode_t mode)
{
	if (!list)
		return false;
	uint64_t start = SDL_GetTicksNS();
	vrx_t2cmd_list_clear(list);
	if ((mode != VRX_COMPILE_OPTIMIZED && mode != VRX_COMPILE_REFERENCE) ||
	    !stream || !ring || !ring->mapped_base || !vrx_registry_active(stream->resources, ring, stream->generation) ||
	    (transforms && transforms->ring != ring))
		return false;
	vrx_upload_plan_t *plan = ring->uploads;
	vrx_uploads_prepare(plan, stream->sorted_count != 0);
	if (!vrx_t2cmd_validate_stream(stream, transforms))
		goto fail;
	vrx_compile_stats_t *stats = &list->stats;
	stats->sort_ns = stream->sort_ns;
	stats->input_draws = (uint32_t)stream->sorted_count;
	stats->peak_bytes = 3ull * stream->sorted_count * sizeof(vrx_sortentry_t);
	for (size_t i = 0; i < stream->num_threads; ++i)
		stats->peak_bytes += stream->buckets[i].arena.head;
	size_t batch_count = 0, batch_index = 0;
	if (mode == VRX_COMPILE_OPTIMIZED && stream->sorted_count) {
		uint64_t batch_start = SDL_GetTicksNS();
		if (!form_batches(list, stream, &batch_count))
			goto fail;
		stats->batch_ns = SDL_GetTicksNS() - batch_start;
		stats->peak_bytes += batch_count * sizeof(*list->batches);
	}
	if (!gather_instances(list, stream, ring, mode) || !vrx_uploads_freeze(plan) ||
	    !emit_uploads(list, ring, mode) || !emit_op(list, VRX_T2OP_BEGIN_RENDER_PASS))
		goto fail;
	uint32_t table_index = plan->producers.count;
	int active_pass = -1, active_pipeline = -1, active_material = -1;
	for (size_t i = 0; i < stream->sorted_count;) {
		vrx_sortentry_t entry    = stream->sorted[i];
		int             pass     = (int)VRX_KEY_GET_PASS(entry.key);
		int             pipeline = (int)VRX_KEY_GET_PIPE(entry.key);
		int             material = (int)VRX_KEY_GET_MATERIAL(entry.key);
		if (active_pass != -1 && active_pass != pass) {
			if (!emit_op(list, VRX_T2OP_END_RENDER_PASS) ||
			    !emit_op(list, VRX_T2OP_BEGIN_RENDER_PASS))
				goto fail;
			active_pipeline = active_material = -1;
		}
		active_pass = pass;
		if (pipeline != active_pipeline) {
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
		if (entry.tag == VRX_GCMD_TAG_INDEXED) {
			const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
			vrx_t2_batch_t batch = indexed_batch(list, mode, cmd, i, &batch_index);
			const vrx_upload_request_t *table = &plan->requests[table_index++];
			uint32_t list_base = table->destination_offset / sizeof(vrx_t2_instance_index_t);
			draw = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_INDEXED, cmd->geometry.count, batch.instances};
			vrx_buffer_handle_t storage = cmd->transforms.buffer;
			if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->geometry.vertices, cmd->geometry.vertex_stride) ||
			    !emit(list, &(vrx_t2cmd_bind_storage_t){VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER, 0, storage}, sizeof(vrx_t2cmd_bind_storage_t)) ||
			    !emit(list, &(vrx_t2cmd_bind_storage_t){VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER, 1, storage}, sizeof(vrx_t2cmd_bind_storage_t)) ||
			    !emit(list, &(vrx_t2cmd_instance_index_offset_t){VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET, list_base},
			        sizeof(vrx_t2cmd_instance_index_offset_t)) ||
			    !emit_buffer(list, VRX_T2OP_BIND_INDEX_BUFFER, cmd->geometry.indices, cmd->geometry.index_format))
				goto fail;
			stats->buffer_changes += 4;
			i = batch.end;
		} else if (entry.tag == VRX_GCMD_TAG_ARRAY) {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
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
	list->ring = ring;
	list->generation = ring->generation;
	list->staging_size = plan->used.staging;
	list->plan_revision = plan->revision;
	vrx_gring_get_usage(ring, &stats->requested_copies, &stats->useful_bytes);
	stats->peak_bytes += vrx_uploads_working_bytes(plan);
	if (transforms)
		stats->peak_bytes += transforms->capacity;
	stats->peak_bytes += list->head;
	stats->compile_ns = SDL_GetTicksNS() - start;
	return true;
fail:
	vrx_uploads_rollback(plan);
	vrx_t2cmd_list_clear(list);
	return false;
}
