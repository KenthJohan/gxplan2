#pragma once

/* Observe the native upload calls independently of compiler counters.
 * Readbacks and initial setup run outside this interval. */
static size_t transfers, regions;
void          __real_vkCmdCopyBuffer(VkCommandBuffer, VkBuffer, VkBuffer, uint32_t, const VkBufferCopy *);
void          __wrap_vkCmdCopyBuffer(VkCommandBuffer cmd, VkBuffer src, VkBuffer dst, uint32_t n, const VkBufferCopy *copies)
{
	for (uint32_t i = 0; i < n; ++i)
		transfers += copies[i].size;
	regions += n;
	__real_vkCmdCopyBuffer(cmd, src, dst, n, copies);
}

void __real_SDL_UploadToGPUBuffer(SDL_GPUCopyPass *, const SDL_GPUTransferBufferLocation *, const SDL_GPUBufferRegion *, bool);
void __wrap_SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *src, const SDL_GPUBufferRegion *dst, bool cycle)
{
	transfers += dst->size;
	++regions;
	__real_SDL_UploadToGPUBuffer(pass, src, dst, cycle);
}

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
	if (s.explicit)
		return;
	vrx_logical_t *l = vrx_logical_build(&desc);
	assert(l);
	for (uint32_t i = 0; i < desc.work_count; i++)
		accesses += l->groups[i].access_count;
	vrx_graph_t *g = vrx_graph_build(l);
	assert(g);
	pairs = g->dependency_count;
	live  = g->live_count;
	for (unsigned i = 0; i < live; i++)
		order[i] = g->schedule[i]->work->id;
	assert(fwrite(order, sizeof(*order), live, binary) == live);
	assert(fwrite(g->dependencies, sizeof(*g->dependencies), pairs, binary) == pairs);
	vrx_graph_free(g);
	vrx_logical_free(l);
}

static void inspect(scene_t s)
{
	const vrx_t2cmd_list_t  *list = &r->commands;
	const vrx_upload_plan_t *plan = list->ring->uploads;
	assert(plan->operation_count == live);
	char path[80];
	snprintf(path, sizeof(path), "%s.records", s.name);
	FILE *raw = fopen(path, "wb");
	assert(raw);
	for (unsigned i = 0; i < live; i++) {
		const vrx_operation_t *op = plan->operations + i;
		const vrx_work_t      *w  = work + order[i] - 1;
		assert(op->kind == w->kind);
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
	drain();
	const vrx_t2cmd_list_t  *list     = &r->commands;
	const vrx_upload_plan_t *p        = r->backend.ring.uploads;
	const vrx_schedule_t    *schedule = &list->workspace->schedule;
	vrx_compile_stats_t      a        = list->stats;
	assert(transfers == a.transferred_bytes && regions == a.emitted_copies);
	assert(transfers == p->producers.useful + p->table_bytes);
	unsigned removed  = s.explicit ? 0 : desc.work_count - live;
	size_t   capacity = r->frame.recording->work_capacity * sizeof(vrx_name_t) +
	                  schedule->graph_capacity * (sizeof(vrx_pass_t) + sizeof(vrx_phase_desc_t)) +
	                  p->operation_capacity * sizeof(vrx_operation_t);
#ifdef REUSE_KEYS
	capacity += schedule->varying_capacity * sizeof(*schedule->varying);
#endif
	size_t spans = 2 * schedule->capacity * sizeof(vrx_entry_t) + schedule->phase_capacity * sizeof(uint32_t);
	printf("%s,%zu,%zu,%u,%u,%u,%u,%zu,%zu,%u,%u,%" PRIu64 ",%zu,%" PRIu64 ",%zu,%zu",
	s.name, accesses, pairs, live, removed, p->producers.useful, p->table_bytes, regions, transfers,
	a.emitted_draws, a.dispatches, a.t1_bytes, list->head, a.peak_bytes, capacity, spans);
#ifndef CURRENT
	audit_end();
#endif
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
