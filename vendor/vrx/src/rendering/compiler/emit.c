#include "plan.h"
#include <stdlib.h>
#include <string.h>

/* A writer owns its cursor and counters. Only the inline writer can
 * grow the list. A counting writer has no bytes and a SIZE_MAX limit. */
typedef struct {
	vrx_t2cmd_list_t *owner;
	uint8_t          *bytes;
	size_t            head, limit;
	uint32_t          pipeline_changes, material_changes;
	uint64_t          sampler_changes, buffer_changes, instances;
} writer_t;

static bool reserve(vrx_t2cmd_list_t *list, size_t required)
{
	if (required <= list->capacity)
		return true;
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
	return true;
}

static bool grow(writer_t *out, size_t size)
{
	size_t required = out->head;
	if (!out->owner || !vrx_t2_add_size(&required, size) || !reserve(out->owner, required))
		return false;
	out->bytes = (uint8_t *)out->owner->buffer;
	out->limit = out->owner->capacity;
	return true;
}

/* T2 operands can start on a four-byte boundary. Keep each fixed size
 * visible to the compiler without relying on aligned typed stores. */
static inline bool emit(writer_t *out, const void *cmd, size_t size)
{
	if (size > out->limit - out->head && !grow(out, size))
		return false;
	if (out->bytes)
		memcpy(out->bytes + out->head, cmd, size);
	out->head += size;
	return true;
}

static bool emit_op(writer_t *out, vrx_t2op_t op)
{
	vrx_t2cmd_op_t cmd = {(uint32_t)op};
	return emit(out, &cmd, sizeof(cmd));
}

static bool emit_handle(writer_t *out, vrx_t2op_t op, uint32_t handle)
{
	vrx_t2cmd_bind_handle_t cmd = {(uint32_t)op, handle};
	return emit(out, &cmd, sizeof(cmd));
}

static bool emit_buffer(writer_t *out, vrx_t2op_t op, vrx_buffer_slice_t slice, uint32_t element_size)
{
	vrx_t2cmd_bind_buffer_t cmd = {(uint32_t)op, element_size, slice};
	return emit(out, &cmd, sizeof(cmd));
}

/* The last packet identifies every established binding in this pass.
 * Layout changes invalidate it before any comparison. */
typedef struct {
	const vrx_packet_t *packet;
	uint32_t            sampler_count;
} bindings_t;

static bool same_pair(const vrx_device_t *device, uint32_t a, uint32_t b, uint32_t slot)
{
	vrx_sampler_pair_t x = device->pair(device->context, a, slot);
	vrx_sampler_pair_t y = device->pair(device->context, b, slot);
	return x.texture == y.texture && x.sampler == y.sampler;
}

static bool material(writer_t *out, bindings_t *state, const vrx_device_t *device, uint32_t id)
{
	if (state->packet && state->packet->material == id)
		return true;
	vrx_material_views_t views;
	if (!device->material(device->context, id, &views) || !emit_handle(out, VRX_T2OP_BIND_MATERIAL, id))
		return false;
	uint32_t count = views.count;
	++out->material_changes;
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
		if (!emit(out, &cmd, sizeof(cmd)))
			return false;
		out->sampler_changes += cmd.count;
		/* A run ending before count already compared the next equal slot. */
		if (i < count)
			++i;
	}
	state->sampler_count = count;
	return true;
}

static bool logical_ids(const vrx_packet_t *packet)
{
	const vrx_indexed_packet_t *indexed = vrx_payload(packet);
	return indexed->flags & VRX_GCMD_INDEXED_LOGICAL_IDS;
}

static bool emit_draw(writer_t *out, const vrx_snapshot_t *snapshot, bindings_t *state,
const vrx_packet_t *packet, const vrx_batch_t *batch)
{
	const bool          indexed  = packet->tag == VRX_INDEXED;
	const vrx_packet_t *previous = state->packet;
	if (!previous || previous->pipeline != packet->pipeline || previous->tag != packet->tag ||
	    (indexed && logical_ids(previous) != logical_ids(packet))) {
		*state = (bindings_t){0};
		if (!emit_handle(out, VRX_T2OP_BIND_PIPELINE, packet->pipeline))
			return false;
		++out->pipeline_changes;
	}
	if (!material(out, state, &snapshot->device, packet->material))
		return false;
	const vrx_geometry_t *g   = vrx_packet_geometry(packet);
	const vrx_geometry_t *old = state->packet ? vrx_packet_geometry(state->packet) : NULL;
	if (!old || vrx_compare_slice(&g->vertices, &old->vertices) || g->vertex_stride != old->vertex_stride) {
		if (!emit_buffer(out, VRX_T2OP_BIND_VERTEX_BUFFER, g->vertices, g->vertex_stride))
			return false;
		++out->buffer_changes;
	}
	if (indexed) {
		const vrx_indexed_packet_t *input     = vrx_payload(packet);
		const vrx_indexed_packet_t *prior     = old ? vrx_payload(state->packet) : NULL;
		bool                        generated = packet->flags & VRX_PACKET_GENERATED;
		if (!prior || generated || (state->packet->flags & VRX_PACKET_GENERATED) || vrx_payload_class(prior->instance_owner) != vrx_payload_class(input->instance_owner)) {
			vrx_buffer_handle_t      payload  = vrx_payload_buffer(snapshot->uploads, input->instance_owner);
			vrx_buffer_handle_t      storage  = generated ? vrx_argument_input(packet)->records.buffer : snapshot->uploads->buffers[VRX_FRAME_STORAGE];
			vrx_t2cmd_bind_storage_t tables[] = {{VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER, 0, payload}, {VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER, 1, storage}};
			if (!emit(out, tables, sizeof(tables)))
				return false;
			out->buffer_changes += 2;
		}
		uint32_t                          base = generated ? vrx_argument_input(packet)->records.byte_offset : snapshot->uploads->requests[batch->request].destination_offset;
		vrx_t2cmd_instance_index_offset_t push = {logical_ids(packet) ? VRX_T2OP_PUSH_LOGICAL_ID_OFFSET : VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET, base / sizeof(vrx_instance_record_t)};
		if (!emit(out, &push, sizeof(push)))
			return false;
		if (!old || vrx_compare_slice(&g->indices, &old->indices) || g->index_format != old->index_format) {
			if (!emit_buffer(out, VRX_T2OP_BIND_INDEX_BUFFER, g->indices, g->index_format))
				return false;
			++out->buffer_changes;
		}
	} else {
		const vrx_gcmd_array_t *array = vrx_payload(packet);
		const vrx_gcmd_array_t *prior = old ? vrx_payload(state->packet) : NULL;
		if (!prior || memcmp(prior->model_matrix, array->model_matrix, sizeof(array->model_matrix))) {
			vrx_t2cmd_model_matrix_t push = {.op = VRX_T2OP_PUSH_MODEL_MATRIX};
			memcpy(push.matrix, array->model_matrix, sizeof(push.matrix));
			if (!emit(out, &push, sizeof(push)))
				return false;
		}
	}
	state->packet         = packet;
	vrx_t2cmd_draw_t draw = {indexed ? VRX_T2OP_DRAW_INDEXED : VRX_T2OP_DRAW_ARRAY, g->count, batch->instances};
	out->instances += draw.instance_count;
	if (packet->flags & VRX_PACKET_INDIRECT) {
		vrx_buffer_slice_t  a    = vrx_argument_input(packet)->arguments;
		vrx_indirect_mode_t mode = vrx_packet_mode(packet);
		if (mode) {
			vrx_t2cmd_run_t run = {{VRX_T2OP_DRAW_INDEXED_RUN, a.byte_offset + 8, a.buffer}, mode, (a.byte_size - 8) / sizeof(vrx_indexed_arguments_t), sizeof(vrx_indexed_arguments_t), a.byte_offset};
			return emit(out, &run, sizeof run);
		}
		vrx_t2cmd_indirect_t cmd = {VRX_T2OP_DRAW_INDEXED_INDIRECT, a.byte_offset, a.buffer};
		return emit(out, &cmd, sizeof cmd);
	}
	return emit(out, &draw, sizeof(draw));
}

/* Interior cuts are immediately after a draw, before any following
 * pass transitions. Only the initial cursor starts outside a pass. */
typedef struct {
	uint32_t   pass, phase, operation;
	size_t     batch;
	bindings_t bindings;
} cursor_t;

static bool encode(writer_t *out, const vrx_workspace_t *w, const vrx_snapshot_t *snapshot, cursor_t cursor, const cursor_t *end)
{
	const vrx_copy_plan_t *copies = &w->copies;
	if (!cursor.batch && copies->count) {
		if (!emit_op(out, VRX_T2OP_BEGIN_COPY_PASS) ||
		    !emit(out, copies->commands, copies->count * sizeof(*copies->commands)) ||
		    !emit_op(out, VRX_T2OP_END_COPY_PASS))
			return false;
	}
	const vrx_upload_plan_t *plan = snapshot->uploads;
	for (;; cursor.pass++) {
		/* An interior cut resumes inside its render group. A range finishing
		 * the pass owns every following non-draw operation up to its next cut. */
		while (cursor.operation < plan->operation_count) {
			const vrx_operation_t *op = plan->operations + cursor.operation++;
			if (op->kind == VRX_WORK_RENDER)
				break;
			if (op->kind == VRX_WORK_COMPUTE) {
				const vrx_dispatch_t *dispatch = &op->dispatch.command;
				vrx_t2cmd_dispatch_t  cmd      = {.op = VRX_T2OP_DISPATCH, .pipeline = dispatch->pipeline};
				memcpy(cmd.groups, dispatch->groups, sizeof(cmd.groups));
				memcpy(cmd.buffers, op->dispatch.buffers, sizeof(cmd.buffers));
				if (!emit(out, &cmd, sizeof(cmd)))
					return false;
			} else if (op->copy.emitted_bytes) {
				vrx_t2cmd_copy_buffer_t cmd = {VRX_T2OP_COPY_BUFFER, op->copy.source.byte_offset, op->copy.source.buffer, op->copy.destination};
				cmd.destination.byte_size   = op->copy.emitted_bytes;
				if (!emit_op(out, VRX_T2OP_BEGIN_COPY_PASS) || !emit(out, &cmd, sizeof(cmd)) ||
				    !emit_op(out, VRX_T2OP_END_COPY_PASS))
					return false;
			}
		}
		if (cursor.pass == w->schedule.pass_count)
			break;
		const vrx_pass_t *pass = w->schedule.passes + cursor.pass;
		if (!cursor.batch) {
			if (plan->graph) {
				const vrx_scheduled_render_t *render = &plan->operations[cursor.operation - 1].render;
				vrx_t2cmd_graph_pass_t        begin  = {{VRX_T2OP_BEGIN_GRAPH_PASS, render->target, render->color}, render->work};
				if (!emit(out, &begin, sizeof(begin)))
					return false;
			} else {
				vrx_t2cmd_render_pass_t begin = {VRX_T2OP_BEGIN_RENDER_PASS, pass->target, pass->color};
				if (!emit(out, &begin, sizeof(begin)))
					return false;
			}
			cursor.bindings = (bindings_t){0};
		}
		for (; cursor.phase < pass->first_phase + pass->phase_count; cursor.phase++) {
			/* The range after a cut owns the next boundary, including
			 * empty groups. A resumed phase already consumed its ID. */
			if (plan->graph && !cursor.batch && cursor.phase != pass->first_phase) {
				const vrx_scheduled_render_t *render = &plan->operations[cursor.operation++].render;
				vrx_t2cmd_graph_group_t       marker = {VRX_T2OP_NEXT_GRAPH_GROUP, render->work};
				if (!emit(out, &marker, sizeof(marker)))
					return false;
			}
			const vrx_phase_plan_t *phase = w->phases + cursor.phase;
			size_t                  stop  = cursor.phase == end->phase ? end->batch : phase->used;
			for (size_t j = cursor.batch; j < stop; ++j) {
				const vrx_batch_t *batch = phase->batches + j;
				if (!emit_draw(out, snapshot, &cursor.bindings, phase->entries[batch->first].packet, batch))
					return false;
			}
			if (cursor.phase == end->phase)
				return true;
			cursor.batch = 0;
		}
		if (!emit_op(out, VRX_T2OP_END_RENDER_PASS))
			return false;
	}
	return true;
}

static void publish(vrx_compile_stats_t *stats, const writer_t *out)
{
	stats->pipeline_changes += out->pipeline_changes;
	stats->material_changes += out->material_changes;
	stats->buffer_changes += out->buffer_changes;
	stats->sampler_changes += out->sampler_changes;
	stats->instances += out->instances;
}

typedef struct {
	const vrx_workspace_t *workspace;
	const vrx_snapshot_t  *snapshot;
	cursor_t               cuts[VRX_MAX_JOBS + 1];
	writer_t               writers[VRX_MAX_JOBS];
} emission_t;

/* A completed draw establishes every binding required for that layout.
 * The previous packet therefore gives the exact state without replaying
 * a prefix. Re-read the immutable sampler count once per interior cut. */
static bool split(emission_t *jobs, uint32_t draws, uint32_t count)
{
	const vrx_workspace_t   *w      = jobs->workspace;
	const vrx_device_t      *device = &jobs->snapshot->device;
	uint32_t                 phase = 0, pass = 0, operation = 0, renders = 0;
	const vrx_upload_plan_t *plan   = jobs->snapshot->uploads;
	size_t                   before = 0;
	for (uint32_t i = 1; i < count; i++) {
		size_t rank = (uint64_t)draws * i / count;
		while (rank - before > w->phases[phase].used)
			before += w->phases[phase++].used;
		while (phase >= w->schedule.passes[pass].first_phase + w->schedule.passes[pass].phase_count)
			++pass;
		const vrx_phase_plan_t *p      = w->phases + phase;
		size_t                  batch  = rank - before;
		const vrx_packet_t     *packet = p->entries[p->batches[batch - 1].first].packet;
		bindings_t              state  = {.packet = packet};
		vrx_material_views_t    views;
		if (!device->material(device->context, packet->material, &views))
			return false;
		state.sampler_count = views.count;
		while (renders < phase && operation < plan->operation_count)
			renders += plan->operations[operation++].kind == VRX_WORK_RENDER;
		while (operation < plan->operation_count && plan->operations[operation].kind != VRX_WORK_RENDER)
			++operation;
		jobs->cuts[i] = (cursor_t){pass, phase, operation, batch, state};
	}
	jobs->cuts[count].phase = w->schedule.phase_count;
	return true;
}

static bool range_job(void *context, uint32_t i)
{
	emission_t *jobs  = context;
	writer_t    local = jobs->writers[i];
	if (!encode(&local, jobs->workspace, jobs->snapshot, jobs->cuts[i], jobs->cuts + i + 1))
		return false;
	jobs->writers[i] = local;
	return !local.bytes || local.head == local.limit;
}

static bool parallel(vrx_t2cmd_list_t *list, const vrx_snapshot_t *snapshot, const vrx_executor_t *executor, uint32_t count)
{
	emission_t jobs = {.workspace = list->workspace, .snapshot = snapshot};
	if (!split(&jobs, list->stats.emitted_draws, count))
		return false;
	for (uint32_t i = 0; i < count; i++)
		jobs.writers[i].limit = SIZE_MAX;
	if (!executor->dispatch(executor->user, count, range_job, &jobs))
		return false;
	size_t total = 0, offsets[VRX_MAX_JOBS];
	for (uint32_t i = 0; i < count; i++) {
		offsets[i] = total;
		if (!vrx_t2_add_size(&total, jobs.writers[i].head))
			return false;
	}
	if (!reserve(list, total))
		return false;
	for (uint32_t i = 0; i < count; i++) {
		writer_t *out = jobs.writers + i;
		*out          = (writer_t){.bytes = (uint8_t *)list->buffer + offsets[i], .limit = out->head};
	}
	if (!executor->dispatch(executor->user, count, range_job, &jobs))
		return false;
	for (uint32_t i = 0; i < count; i++)
		publish(&list->stats, &jobs.writers[i]);
	list->head = total;
	return true;
}

bool vrx_emit(vrx_t2cmd_list_t *list, const vrx_snapshot_t *snapshot, const vrx_executor_t *executor)
{
	const vrx_workspace_t *w      = list->workspace;
	const vrx_copy_plan_t *copies = &w->copies;
	list->stats.emitted_copies    = copies->count;
	for (size_t i = 0; i < copies->count; i++)
		list->stats.transferred_bytes += copies->commands[i].destination.byte_size;
	uint32_t draws = list->stats.emitted_draws;
	if (executor && draws >= 2) {
		uint32_t count = executor->workers < VRX_MAX_JOBS ? executor->workers : VRX_MAX_JOBS;
		return parallel(list, snapshot, executor, count < draws ? count : draws);
	}
	writer_t out = {.owner = list, .bytes = (uint8_t *)list->buffer, .limit = list->capacity};
	cursor_t end = {.phase = w->schedule.phase_count};
	if (!encode(&out, w, snapshot, (cursor_t){0}, &end))
		return false;
	publish(&list->stats, &out);
	list->head = out.head;
	return true;
}
