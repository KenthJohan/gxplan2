#include "plan.h"
#include <stdlib.h>
#include <string.h>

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

/* A cache belongs to one physical pass and one compatible shader layout.
 * All references point into the sealed recording. */
typedef struct {
	const vrx_packet_t   *packet;
	const vrx_geometry_t *geometry;
	const float          *matrix;
	uint32_t              sampler_count;
} bindings_t;

static bool same_pair(const vrx_device_t *device, uint32_t a, uint32_t b, uint32_t slot)
{
	vrx_sampler_pair_t x = device->pair(device->context, a, slot);
	vrx_sampler_pair_t y = device->pair(device->context, b, slot);
	return x.texture == y.texture && x.sampler == y.sampler;
}

static bool material(vrx_t2cmd_list_t *list, bindings_t *state, const vrx_device_t *device, uint32_t id)
{
	if (state->packet && state->packet->material == id)
		return true;
	uint32_t count;
	if (!device->material_size(device->context, id, &count) || !emit_handle(list, VRX_T2OP_BIND_MATERIAL, id))
		return false;
	++list->stats.material_changes;
	uint32_t i = 0;
	while (i < count) {
		if (i < state->sampler_count && same_pair(device, state->packet->material, id, i)) {
			++i;
			continue;
		}
		uint32_t start = i++;
		while (i < count && (i >= state->sampler_count || !same_pair(device, state->packet->material, id, i)))
			++i;
		vrx_t2cmd_samplers_t cmd = {VRX_T2OP_BIND_SAMPLERS, id, start, i - start};
		if (!emit(list, &cmd, sizeof(cmd)))
			return false;
		list->stats.sampler_changes += cmd.count;
	}
	state->sampler_count = count;
	return true;
}

static bool logical_ids(const vrx_packet_t *packet)
{
	const vrx_indexed_packet_t *indexed = vrx_payload(packet);
	return indexed->flags & VRX_GCMD_INDEXED_LOGICAL_IDS;
}

static bool emit_draw(vrx_t2cmd_list_t *list, const vrx_snapshot_t *snapshot, bindings_t *state,
const vrx_packet_t *packet, const vrx_batch_t *batch)
{
	const bool          indexed  = packet->tag == VRX_INDEXED;
	const vrx_packet_t *previous = state->packet;
	if (!previous || previous->pipeline != packet->pipeline || previous->tag != packet->tag ||
	    (indexed && logical_ids(previous) != logical_ids(packet))) {
		*state = (bindings_t){0};
		if (!emit_handle(list, VRX_T2OP_BIND_PIPELINE, packet->pipeline))
			return false;
		++list->stats.pipeline_changes;
	}
	if (!material(list, state, &snapshot->device, packet->material))
		return false;
	const vrx_gcmd_array_t     *array = vrx_payload(packet);
	const vrx_indexed_packet_t *mesh  = vrx_payload(packet);
	const vrx_geometry_t       *g     = indexed ? &mesh->geometry : &array->geometry;
	const vrx_geometry_t       *old   = state->geometry;
	if (!old || !vrx_same_slice(g->vertices, old->vertices) || g->vertex_stride != old->vertex_stride) {
		if (!emit_buffer(list, VRX_T2OP_BIND_VERTEX_BUFFER, g->vertices, g->vertex_stride))
			return false;
		++list->stats.buffer_changes;
	}
	if (indexed) {
		if (!old) {
			vrx_buffer_handle_t      storage  = snapshot->uploads->buffers[VRX_FRAME_STORAGE];
			vrx_t2cmd_bind_storage_t tables[] = {{VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER, 0, storage}, {VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER, 1, storage}};
			if (!emit(list, tables, sizeof(tables)))
				return false;
			list->stats.buffer_changes += 2;
		}
		const vrx_upload_request_t       *table = snapshot->uploads->requests + batch->request;
		vrx_t2cmd_instance_index_offset_t push  = {logical_ids(packet) ? VRX_T2OP_PUSH_LOGICAL_ID_OFFSET : VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET, table->destination_offset / sizeof(vrx_instance_record_t)};
		if (!emit(list, &push, sizeof(push)))
			return false;
		if (!old || !vrx_same_slice(g->indices, old->indices) || g->index_format != old->index_format) {
			if (!emit_buffer(list, VRX_T2OP_BIND_INDEX_BUFFER, g->indices, g->index_format))
				return false;
			++list->stats.buffer_changes;
		}
	} else if (!state->matrix || memcmp(state->matrix, array->model_matrix, sizeof(array->model_matrix))) {
		vrx_t2cmd_model_matrix_t push = {.op = VRX_T2OP_PUSH_MODEL_MATRIX};
		memcpy(push.matrix, array->model_matrix, sizeof(push.matrix));
		if (!emit(list, &push, sizeof(push)))
			return false;
		state->matrix = array->model_matrix;
	}
	state->geometry       = g;
	state->packet         = packet;
	vrx_t2cmd_draw_t draw = {indexed ? VRX_T2OP_DRAW_INDEXED : VRX_T2OP_DRAW_ARRAY, g->count, batch->instances};
	++list->stats.emitted_draws;
	list->stats.instances += draw.instance_count;
	return emit(list, &draw, sizeof(draw));
}

bool vrx_emit(vrx_t2cmd_list_t *list, const vrx_snapshot_t *snapshot)
{
	const vrx_workspace_t *w      = list->workspace;
	const vrx_copy_plan_t *copies = &w->copies;
	if (copies->count) {
		if (!emit_op(list, VRX_T2OP_BEGIN_COPY_PASS) ||
		    !emit(list, copies->commands, copies->count * sizeof(*copies->commands)) ||
		    !emit_op(list, VRX_T2OP_END_COPY_PASS))
			return false;
		list->stats.emitted_copies = copies->count;
		for (size_t i = 0; i < copies->count; ++i)
			list->stats.transferred_bytes += copies->commands[i].destination.byte_size;
	}
	for (uint32_t p = 0; p < w->schedule.pass_count; ++p) {
		const vrx_pass_t       *pass  = w->schedule.passes + p;
		vrx_t2cmd_render_pass_t begin = {VRX_T2OP_BEGIN_RENDER_PASS, pass->color};
		if (!emit(list, &begin, sizeof(begin)))
			return false;
		bindings_t state = {0};
		for (uint32_t i = 0; i < pass->phase_count; ++i) {
			const vrx_phase_plan_t *phase = w->phases + pass->first_phase + i;
			for (size_t j = 0; j < phase->used; ++j) {
				const vrx_batch_t *batch = phase->batches + j;
				if (!emit_draw(list, snapshot, &state, phase->entries[batch->first].packet, batch))
					return false;
			}
		}
		if (!emit_op(list, VRX_T2OP_END_RENDER_PASS))
			return false;
	}
	return true;
}
