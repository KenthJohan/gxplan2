#pragma once
/* Test-only GNU linker probe. Sample adjacent planned indexed draws after
 * batching. Avoid a full second walk just to decide whether to dispatch. */
static enum strategy policy;
static uint64_t      estimate_ns, estimate;
static bool          split_emit;

bool __real_vrx_emit(vrx_t2cmd_list_t *, const vrx_snapshot_t *, const vrx_executor_t *);

static uint64_t weight(const vrx_device_t *device, const vrx_packet_t *a, const vrx_packet_t *b)
{
	vrx_material_views_t views = {0};
	if (a->material != b->material)
		assert(device->material(device->context, b->material, &views));
	uint32_t slots = views.count;
	if (policy == COMPLEXITY)
		return 1 + slots / 2;
	const vrx_indexed_packet_t *x = vrx_payload(a), *y = vrx_payload(b);
	uint64_t                    bytes = sizeof(vrx_t2cmd_draw_t) + sizeof(vrx_t2cmd_instance_index_offset_t);
	if (!vrx_same_slice(x->geometry.vertices, y->geometry.vertices))
		bytes += sizeof(vrx_t2cmd_bind_buffer_t);
	if (!vrx_same_slice(x->geometry.indices, y->geometry.indices))
		bytes += sizeof(vrx_t2cmd_bind_buffer_t);
	if (a->material != b->material)
		bytes += sizeof(vrx_t2cmd_bind_handle_t);
	bool changed = false;
	for (unsigned i = 0; i < slots; i++) {
		vrx_sampler_pair_t left      = device->pair(device->context, a->material, i);
		vrx_sampler_pair_t right     = device->pair(device->context, b->material, i);
		bool               different = left.texture != right.texture || left.sampler != right.sampler;
		if (different && !changed)
			bytes += sizeof(vrx_t2cmd_samplers_t);
		changed = different;
	}
	return bytes;
}

bool __wrap_vrx_emit(vrx_t2cmd_list_t *list, const vrx_snapshot_t *snapshot, const vrx_executor_t *executor)
{
	estimate = estimate_ns = 0;
	uint64_t draws         = list->stats.emitted_draws;
	if (executor && (policy == COMPLEXITY || policy == BYTES)) {
		uint64_t               start = SDL_GetTicksNS();
		const vrx_workspace_t *w     = list->workspace;
		uint64_t               sum = 0, before = 0;
		unsigned               phase = 0;
		for (unsigned i = 0; i < 32; i++) {
			uint64_t rank = draws * (2 * i + 1) / 64;
			while (rank >= before + w->phases[phase].used)
				before += w->phases[phase++].used;
			const vrx_phase_plan_t *p = w->phases + phase;
			assert(rank > before);
			const vrx_batch_t *b = p->batches + (rank - before);
			sum += weight(&snapshot->device, p->entries[b[-1].first].packet, p->entries[b->first].packet);
		}
		estimate = sum * draws / 32;
		if (estimate < (policy == BYTES ? 512 * 1024u : vrx_parallel_thresholds.emit))
			executor = NULL;
		estimate_ns = SDL_GetTicksNS() - start;
	}
	split_emit = executor && draws >= 2;
	return __real_vrx_emit(list, snapshot, executor);
}

static uint64_t worker_time(test_pool_t *pool)
{
	uint64_t total = 0;
	for (unsigned i = 0; i < pool->executor.workers; i++) {
		clockid_t       id;
		struct timespec t;
		assert(!pthread_getcpuclockid(pool->threads[i], &id));
		assert(!clock_gettime(id, &t));
		total += (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
	}
	return total;
}
