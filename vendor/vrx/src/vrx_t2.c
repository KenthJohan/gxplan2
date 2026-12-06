#include "vrx/vrx_t2.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_gring.h"
#include "vrx/vrx_key.h"
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>

void vrx_t2cmd_list_init(vrx_t2cmd_list_t *list)
{
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_free(vrx_t2cmd_list_t *list)
{
	free(list->buffer);
	memset(list, 0, sizeof(*list));
}

void vrx_t2cmd_list_clear(vrx_t2cmd_list_t *list)
{
	list->head = 0;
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

static bool emit_buffer(vrx_t2cmd_list_t *list, vrx_t2op_t op, uint32_t handle, uint32_t offset)
{
	vrx_t2cmd_bind_buffer_t cmd = {(uint32_t)op, handle, offset};
	return emit(list, &cmd, sizeof(cmd));
}

static bool vrx_t2cmd_validate_stream(const vrx_stream_t *stream)
{
	if (!stream || !stream->buckets || !stream->sorted || !stream->sorted_valid ||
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
		if (entry.thread_id >= stream->num_threads || (i && stream->sorted[i - 1].key > entry.key))
			return false;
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
			if (!cmd->count || !cmd->instance_count || (cmd->flags & ~VRX_GCMD_INDEXED_BATCHABLE))
				return false;
		} else {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			if (!cmd->count || !cmd->instance_count)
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
	return (next->flags & VRX_GCMD_INDEXED_BATCHABLE) && next->vbo_handle == first->vbo_handle &&
	    next->ibo_handle == first->ibo_handle && next->vertex_byte_offset == first->vertex_byte_offset &&
	    next->index_byte_offset == first->index_byte_offset && next->count == first->count;
}

static bool vrx_t2cmd_transform_range_valid(const vrx_gring_allocator_t *ring, uint32_t first_index,
    uint32_t count)
{
	if (!ring || !ring->mapped_base || !count)
		return false;
	uint32_t start, size;
	vrx_gring_get_transform_range(ring, &start, &size);
	uint64_t offset = (uint64_t)first_index * sizeof(float[16]);
	uint64_t bytes  = (uint64_t)count * sizeof(float[16]);
	return offset <= UINT32_MAX && offset >= start && offset <= (uint64_t)start + size &&
	    bytes <= (uint64_t)start + size - offset;
}

bool vrx_t2cmd_compile(vrx_t2cmd_list_t *list, const vrx_stream_t *stream, vrx_gring_allocator_t *ring)
{
	if (!list)
		return false;
	vrx_t2cmd_list_clear(list);
	if (!vrx_t2cmd_validate_stream(stream))
		return false;
	if (!emit_op(list, VRX_T2OP_BEGIN_RENDER_PASS))
		goto fail;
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
			active_pipeline = pipeline;
			active_material = -1;
		}
		if (material != active_material) {
			if (!emit_handle(list, VRX_T2OP_BIND_MATERIAL, (uint32_t)material))
				goto fail;
			active_material = material;
		}
		vrx_t2cmd_model_matrix_t matrix = {.op = VRX_T2OP_PUSH_MODEL_MATRIX};
		vrx_t2cmd_draw_t         draw;
		if (entry.tag == VRX_GCMD_TAG_INDEXED) {
			const vrx_gcmd_indexed_t *cmd = vrx_stream_payload(stream, entry);
			size_t batch_end = i + 1;
			uint64_t instances = cmd->instance_count;
			if (cmd->flags & VRX_GCMD_INDEXED_BATCHABLE) {
				while (batch_end < stream->sorted_count &&
				    vrx_t2cmd_same_batch(stream, entry, cmd, stream->sorted[batch_end])) {
					const vrx_gcmd_indexed_t *next = vrx_stream_payload(stream, stream->sorted[batch_end]);
					instances += next->instance_count;
					if (instances > UINT32_MAX)
						goto fail;
					++batch_end;
				}
			}
			if (!ring || instances > UINT32_MAX / sizeof(vrx_t2_instance_index_t))
				goto fail;
			for (size_t batch_i = i; batch_i < batch_end; ++batch_i) {
				const vrx_gcmd_indexed_t *batched = vrx_stream_payload(stream, stream->sorted[batch_i]);
				if (!vrx_t2cmd_transform_range_valid(ring, batched->transform_index, batched->instance_count))
					goto fail;
			}
			vrx_gring_slice_t index_list;
			uint32_t index_list_bytes = (uint32_t)(instances * sizeof(vrx_t2_instance_index_t));
			if (!vrx_gring_alloc(ring, VRX_GRING_INSTANCE_INDEX, index_list_bytes, 16, &index_list))
				goto fail;
			vrx_t2_instance_index_t *indices = index_list.cpu_ptr;
			size_t write_index = 0;
			for (size_t batch_i = i; batch_i < batch_end; ++batch_i) {
				const vrx_gcmd_indexed_t *batched = vrx_stream_payload(stream, stream->sorted[batch_i]);
				for (uint32_t instance = 0; instance < batched->instance_count; ++instance) {
					indices[write_index++] = (vrx_t2_instance_index_t){
					.index = batched->transform_index + instance,
					};
				}
			}
			uint32_t list_base = index_list.byte_offset / sizeof(vrx_t2_instance_index_t);
			draw = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_INDEXED, cmd->count, (uint32_t)instances};
			if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->vbo_handle, cmd->vertex_byte_offset) ||
			    !emit_handle(list, VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER,
			        ring->gpu_buffer_handle + VRX_GRING_STORAGE) ||
			    !emit(list, &(vrx_t2cmd_bind_storage_t){VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER,
			        ring->gpu_buffer_handle + VRX_GRING_STORAGE, 1}, sizeof(vrx_t2cmd_bind_storage_t)) ||
			    !emit(list, &(vrx_t2cmd_instance_index_offset_t){VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET, list_base},
			        sizeof(vrx_t2cmd_instance_index_offset_t)) ||
			    !emit_buffer(list, VRX_T2OP_BIND_INDEX_BUFFER, cmd->ibo_handle, cmd->index_byte_offset))
				goto fail;
			i = batch_end;
		} else if (entry.tag == VRX_GCMD_TAG_ARRAY) {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			memcpy(matrix.matrix, cmd->model_matrix, sizeof(matrix.matrix));
			draw = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_ARRAY, cmd->count, cmd->instance_count};
			if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->vbo_handle, cmd->vertex_byte_offset) ||
			    !emit(list, &matrix, sizeof(matrix)))
				goto fail;
			++i;
		} else {
			goto fail;
		}
		if (!emit(list, &draw, sizeof(draw)))
			goto fail;
	}
	if (!emit_op(list, VRX_T2OP_END_RENDER_PASS))
		goto fail;
	return true;
fail:
	vrx_t2cmd_list_clear(list);
	return false;
}
