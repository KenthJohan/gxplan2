#pragma once

#include "../../../support/gpu/transfers.h"
#include "compiler/execution.h"
#include "recording/declarations.h"

static unsigned live, order[PRODUCERS + VIEWS];
static size_t   pairs, accesses;
static FILE    *binary;
static void     reference(scene_t s)
{
	char path[80];
	snprintf(path, sizeof(path), "%s.bin", s.name);
	binary = fopen(path, "wb");
	assert(binary);
	pairs = accesses = live = 0;
}

/* Reserve real frame generations in the historical order before setup
 * consumes identities for plan revisions. Only frame_allocator.o uses
 * this link probe. Each identity is issued once, with no T2 edits. */
extern __typeof__(vrx_next_generation) __real_vrx_next_generation;
static uint64_t                        generations[SDL_arraysize(scenes)];
static unsigned                        pending_generations;

static void reserve_generations(void)
{
	while (pending_generations < SDL_arraysize(scenes))
		generations[pending_generations++] = __real_vrx_next_generation();
}

uint64_t __wrap_vrx_next_generation(void)
{
	if (!pending_generations)
		return __real_vrx_next_generation();
	return generations[SDL_arraysize(scenes) - pending_generations--];
}

static void schedule(const vrx_logical_t *l, const vrx_graph_t *g)
{
	for (unsigned i = 0; i < l->desc->work_count; i++)
		accesses += l->groups[i].access_count;
	pairs = g->dependency_count;
	live  = g->live_count;
	for (unsigned i = 0; i < live; i++)
		order[i] = g->schedule[i]->work->id;
	assert(fwrite(order, sizeof(*order), live, binary) == live);
	assert(fwrite(g->dependencies, sizeof(*g->dependencies), pairs, binary) == pairs);
}

extern __typeof__(vrx_build_compact_schedule) __real_vrx_build_compact_schedule;
vrx_execution_t                              *__wrap_vrx_build_compact_schedule(const vrx_logical_t *l)
{
	assert(!selected);
	vrx_graph_t *g = vrx_graph_build(l);
	assert(g);
	schedule(l, g);
	vrx_graph_free(g);
	vrx_execution_t *execution = __real_vrx_build_compact_schedule(l);
	assert(execution && execution->count == live);
	for (unsigned i = 0; i < live; i++)
		assert(l->groups[execution->steps[i].group].work->id == order[i]);
	return execution;
}

/* Save actual bytes separately from the normalized 7F.2 comparison.
 * Decode the shader's base and draw count from T2. Each source packet in
 * these scenes selects one matrix and requests its original logical ID. */
static void selections(scene_t s, const vrx_t2cmd_list_t *list)
{
	const vrx_upload_plan_t *plan = list->ring->uploads;
	char                     path[80];
	snprintf(path, sizeof(path), "%s.t2", s.name);
	FILE *t2 = fopen(path, "wb");
	assert(t2 && fwrite(list->buffer, list->head, 1, t2) == 1 && !fclose(t2));
	snprintf(path, sizeof(path), "%s.csv", s.name);
	FILE *out = fopen(path, "w");
	assert(out);
	unsigned group = 0, draw = 0, request = plan->producers.count;
	uint32_t base = UINT32_MAX;
	for (size_t cursor = 0; cursor < list->head;) {
		const uint8_t *cmd = list->buffer + cursor;
		uint32_t       op;
		assert(list->head - cursor >= sizeof op);
		memcpy(&op, cmd, sizeof op);
		size_t size = vrx_t2_op_size(op);
		assert(size && size <= list->head - cursor);
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_graph_pass_t pass;
			memcpy(&pass, cmd, sizeof pass);
			group = pass.work;
		} else if (op == VRX_T2OP_NEXT_GRAPH_GROUP) {
			vrx_t2cmd_graph_group_t marker;
			memcpy(&marker, cmd, sizeof marker);
			group = marker.work;
		} else if (op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET) {
			vrx_t2cmd_instance_index_offset_t push;
			memcpy(&push, cmd, sizeof push);
			base = push.index;
		} else if (op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t d;
			memcpy(&d, cmd, sizeof d);
			assert(s.indexed && request < plan->used.count);
			const vrx_upload_request_t *table = plan->requests + request++;
			assert(base * sizeof(vrx_instance_record_t) == table->destination_offset);
			assert(d.instance_count * sizeof(vrx_instance_record_t) == table->bytes);
			const uint8_t *bytes = vrx_record_address(list->ring, table->source_offset);
			for (unsigned j = 0; j < d.instance_count; ++j) {
				vrx_instance_record_t ref;
				memcpy(&ref, bytes + j * sizeof ref, sizeof ref);
				unsigned origin = list->ring->frame_index * plan->limits.storage_bytes;
				unsigned input  = (ref.byte_offset - origin) / 64;
				assert(input < s.draws && ref.byte_offset == origin + 64 * input);
				assert(group == (s.explicit ? 0 : 1 + input / (s.draws / s.views)));
				assert(ref.sequence == (s.order == VRX_PHASE_BACK_TO_FRONT ? input * 100003u : input));
				assert(!ref.local_id && !ref.reserved);
				fprintf(out, "%s,%u,%u,%u,%u,%u,%u,%u\n", s.name, group, draw, base + j, ref.byte_offset, input, ref.sequence, ref.local_id);
			}
			++draw;
			base = UINT32_MAX;
		}
		cursor += size;
	}
	assert(request == plan->used.count && !fclose(out));
}

static void inspect(scene_t s)
{
	const vrx_t2cmd_list_t  *list = &r->commands;
	const vrx_upload_plan_t *plan = list->ring->uploads;
	if (selected)
		schedule(selected->logical, r->frame.recording->plan.schedule->graph);
	assert(plan->operation_count == live && list->stats.live_groups == live);
	assert(list->stats.declared_groups == (s.explicit ? 0 : (s.views + s.writers)));
	if (s.chain)
		assert(live == 4 && !memcmp(order, (unsigned[]){4, 1, 2, 3}, 4 * sizeof(*order)));
	selections(s, list);
	char path[80];
	snprintf(path, sizeof(path), "%s.records", s.name);
	FILE *raw = fopen(path, "wb");
	assert(raw);
	for (unsigned i = 0; i < live; i++) {
		const vrx_operation_t *op = plan->operations + i;
		assert(op->kind == (order[i] <= s.views ? VRX_WORK_RENDER : VRX_WORK_COMPUTE));
		if (op->kind == VRX_WORK_RENDER)
			assert(op->render.work == order[i]);
		else
			assert(op->kind == VRX_WORK_COMPUTE && op->dispatch.buffers[1].byte_offset == 24 * (order[i] - 1 - s.views));
	}
	assert(fwrite(list->buffer, list->head, 1, binary) == 1);
	for (unsigned i = plan->producers.count; i < plan->used.count; i++) {
		const vrx_upload_request_t *req   = plan->requests + i;
		const uint8_t              *bytes = vrx_record_address(list->ring, req->source_offset);
		assert(fwrite(bytes, req->bytes, 1, raw) == 1);
		/* Only the unit of word zero changed since the frozen matrix control. */
		assert(req->bytes % sizeof(vrx_instance_record_t) == 0);
		for (size_t j = 0; j < req->bytes; j += sizeof(vrx_instance_record_t)) {
			vrx_instance_record_t record;
			memcpy(&record, bytes + j, sizeof record);
			assert(record.byte_offset % 64 == 0);
			record.byte_offset /= 64;
			assert(fwrite(&record, sizeof record, 1, binary) == 1);
		}
	}
	assert(!fclose(raw));
	assert(!fclose(binary));
}

static void readback(scene_t s)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(images.context.gpu.device) == VK_SUCCESS);
	const vrx_t2cmd_list_t  *list     = &r->commands;
	const vrx_upload_plan_t *p        = r->backend.ring.uploads;
	const vrx_schedule_t    *schedule = &list->workspace->schedule;
	vrx_compile_stats_t      a        = list->stats;
	assert(transfers == a.transferred_bytes && regions == a.emitted_copies);
	assert(transfers == p->producers.useful + p->table_bytes);
	unsigned removed  = s.explicit ? 0 : (s.views + s.writers) - live;
	size_t   capacity = vrx_graph_capacity(r->frame.recording) +
	                  schedule->graph_capacity * (sizeof(vrx_pass_t) + sizeof(vrx_phase_desc_t)) +
	                  p->operation_capacity * sizeof(vrx_operation_t) + vrx_frozen_draw_capacity_bytes(p);
	size_t spans = 2 * schedule->capacity * sizeof(vrx_entry_t) + schedule->phase_capacity * sizeof(uint32_t);
	printf("%s,%zu,%zu,%u,%u,%u,%u,%zu,%zu,%u,%u,%" PRIu64 ",%zu,%" PRIu64 ",%zu,%zu",
	s.name, accesses, pairs, live, removed, p->producers.useful, p->table_bytes, regions, transfers,
	a.emitted_draws, a.dispatches, a.t1_bytes, list->head, a.peak_bytes, capacity, spans);
	puts("");
	vrx_backend_state_t *state = r->backend.state;
	unsigned             slot  = (state->slot + VRX_FRAMES_IN_FLIGHT - 1) % VRX_FRAMES_IN_FLIGHT;
	assert(state->pending[slot] && state->compute.pool.counts[slot] == !!a.dispatches);
	assert(r->bindings.pipelines.counts[slot] == 1);
}

/* Release the registrations while referenced and rotate through the last
 * referencing slot. A device idle alone does not retire VRX slot pins. */
static void retire(void)
{
	vrx_backend_state_t *state = r->backend.state;
	assert(vrx_renderer_release_compute(r, compute) && vrx_renderer_release_buffer(r, generated));
	assert(vrx_renderer_release_pipeline(r, indexed));
	vrx_phase_desc_t phase = {0};
	vrx_pass_desc_t  pass  = {.phases = &phase, .phase_count = 1};
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++) {
		unsigned slot = state->slot;
		assert(state->pending[slot] && state->compute.pool.counts[slot] == 1);
		assert(vrx_renderer_begin(r, &(vrx_frame_desc_t){&pass, 1}));
		assert(!state->pending[slot] && !state->compute.pool.counts[slot] && !r->bindings.pipelines.counts[slot]);
		assert(vrx_renderer_end(r));
	}
}
