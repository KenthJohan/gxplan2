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
			if (!cmd->count || !cmd->instance_count)
				return false;
		} else {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			if (!cmd->count || !cmd->instance_count)
				return false;
		}
	}
	return true;
}

bool vrx_t2cmd_compile(vrx_t2cmd_list_t *list, const vrx_stream_t *stream)
{
	if (!list)
		return false;
	vrx_t2cmd_list_clear(list);
	if (!vrx_t2cmd_validate_stream(stream))
		return false;
	if (!emit_op(list, VRX_T2OP_BEGIN_RENDER_PASS))
		goto fail;
	int active_pass = -1, active_pipeline = -1, active_material = -1;
	for (size_t i = 0; i < stream->sorted_count; ++i) {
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
			draw = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_INDEXED, cmd->count, cmd->instance_count};
			if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->vbo_handle, cmd->vertex_byte_offset) ||
			    !emit_handle(list, VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER, VRX_GRING_STORAGE) ||
			    !emit(list, &(vrx_t2cmd_transform_index_t){VRX_T2OP_PUSH_TRANSFORM_INDEX, cmd->transform_index},
			        sizeof(vrx_t2cmd_transform_index_t)) ||
			    !emit_buffer(list, VRX_T2OP_BIND_INDEX_BUFFER, cmd->ibo_handle, cmd->index_byte_offset))
				goto fail;
		} else if (entry.tag == VRX_GCMD_TAG_ARRAY) {
			const vrx_gcmd_array_t *cmd = vrx_stream_payload(stream, entry);
			memcpy(matrix.matrix, cmd->model_matrix, sizeof(matrix.matrix));
			draw = (vrx_t2cmd_draw_t){VRX_T2OP_DRAW_ARRAY, cmd->count, cmd->instance_count};
			if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, cmd->vbo_handle, cmd->vertex_byte_offset) ||
			    !emit(list, &matrix, sizeof(matrix)))
				goto fail;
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
