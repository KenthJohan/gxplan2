#pragma once

/* Test the measured crossover on dense producer images. Only estimate
 * savings where each destination would collapse to one contiguous copy.
 * The runner knows the upper bound on the generated suffix. */
static bool profitable(const vrx_upload_plan_t *plan, uint32_t generated)
{
	const vrx_frame_usage_t *used   = &plan->used;
	uint64_t                 end    = ((uint64_t)used->staging + 255) & ~UINT64_C(255);
	unsigned                 active = 0;
	for (unsigned a = 0; a < VRX_FRAME_ARENAS; ++a) {
		active += used->destination[a] != 0;
		end += used->destination[a];
	}
	if (active < 2 || end + generated > plan->limits.staging_bytes)
		return false;
	uint32_t heads[VRX_FRAME_ARENAS] = {0};
	unsigned runs                    = 0;
	for (unsigned i = 0; i < used->count; ++i) {
		const vrx_upload_request_t *r = plan->requests + i;
		if (r->destination_offset % vrx_frame_capacity(&plan->limits, r->arena) != heads[r->arena])
			return false;
		heads[r->arena] += vrx_transfer_bytes(r->bytes);
		if (!i || r->arena != r[-1].arena || r->source_offset != r[-1].source_offset + vrx_transfer_bytes(r[-1].bytes))
			++runs;
	}
	return runs >= active + 64;
}

/* Experimental post-join placement, before generated tables. This runner
 * compiles each input once. Keep original spans intact and use a disjoint
 * suffix. Preserve order within each destination, even across gaps. */
static uint32_t pack_producers(vrx_gring_allocator_t *ring)
{
	/* Serial runner, fixed maximum producer count across all scenes. */
	static vrx_upload_request_t scratch[WRITES];
	vrx_upload_plan_t          *plan   = ring->uploads;
	vrx_frame_usage_t          *used   = &plan->used;
	uint32_t                    start  = (used->staging + 255) & ~255u;
	uint32_t                    cursor = start, count = 0, owner = 0;
	for (unsigned a = 0; a < VRX_FRAME_ARENAS; ++a) {
		uint32_t base = ring->frame_index * vrx_frame_capacity(&plan->limits, a);
		CHECK(used->destination[a] <= plan->limits.staging_bytes - cursor);
		for (unsigned j = 0; j < used->count; ++j) {
			vrx_upload_request_t r = plan->requests[j];
			if (r.arena != a)
				continue;
			uint32_t dst = cursor + (r.destination_offset - base);
			memcpy(ring->mapped_base + dst, ring->mapped_base + r.source_offset, vrx_transfer_bytes(r.bytes));
			/* The storage pass visits instance owners in reservation order. */
			if (owner < used->owners && plan->owners[owner].request == j)
				plan->owners[owner++].request = count;
			r.source_offset  = dst;
			scratch[count++] = r;
		}
		cursor += used->destination[a];
	}
	CHECK(count == used->count && owner == used->owners);
	memcpy(plan->requests, scratch, count * sizeof(*scratch));
	used->staging = cursor;
	return count * sizeof(*scratch);
}

/* Read the submitted slot before reuse. Only this test needs native access
 * to the private frame buffers. Pack storage before vertex for comparison. */
static void download_buffer(vrx_backend_t *backend, SDL_GPUCopyPass *pass, SDL_GPUTransferBuffer *download,
vrx_frame_arena_t arena, uint32_t bytes, uint32_t offset)
{
	vrx_gring_allocator_t        *ring   = &backend->ring;
	vrx_upload_plan_t            *plan   = ring->uploads;
	SDL_GPUBufferRegion           region = {vrx_registry_native(backend->resources, plan->buffers[arena]),
	          ring->frame_index * vrx_frame_capacity(&plan->limits, arena), bytes};
	SDL_GPUTransferBufferLocation dst    = {download, offset};
	SDL_DownloadFromGPUBuffer(pass, &region, &dst);
}

/* Initialize real destination gaps in all slots before any measured work. */
static void prime(vrx_backend_t *b, SDL_GPUDevice *device)
{
	SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 16 * WRITES};
	SDL_GPUTransferBuffer          *src  = SDL_CreateGPUTransferBuffer(device, &info);
	CHECK(src);
	void *mapped = SDL_MapGPUTransferBuffer(device, src, false);
	CHECK(mapped);
	memset(mapped, 0xcd, info.size);
	SDL_UnmapGPUTransferBuffer(device, src);
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	CHECK(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	CHECK(pass);
	vrx_upload_plan_t *plan   = b->ring.uploads;
	SDL_GPUBuffer     *buffer = vrx_registry_native(b->resources, plan->buffers[VRX_FRAME_STORAGE]);
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		SDL_GPUBufferRegion dst = {buffer, i * plan->limits.storage_bytes, info.size};
		SDL_UploadToGPUBuffer(pass, &(SDL_GPUTransferBufferLocation){src, 0}, &dst, false);
	}
	SDL_EndGPUCopyPass(pass);
	CHECK(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	SDL_ReleaseGPUTransferBuffer(device, src);
}
