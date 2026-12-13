#include "registry.h"
#include <stdlib.h>
#include <string.h>

uint32_t vrx_frame_capacity(const vrx_frame_limits_t *limits, vrx_frame_arena_t arena)
{
	switch (arena) {
	case VRX_FRAME_VERTEX:
		return limits->vertex_bytes;
	case VRX_FRAME_INDEX:
		return limits->index_bytes;
	case VRX_FRAME_STORAGE:
		return limits->storage_bytes;
	default:
		return 0;
	}
}

bool vrx_gring_allocator_init(vrx_gring_allocator_t *ring, const vrx_frame_limits_t *limits)
{
	if (!ring || !limits || !limits->max_uploads || !limits->staging_bytes || limits->staging_bytes % 256)
		return false;
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i) {
		uint32_t bytes = vrx_frame_capacity(limits, i);
		if (!bytes || bytes % 256 || bytes > UINT32_MAX / VRX_FRAMES_IN_FLIGHT)
			return false;
	}
	vrx_upload_plan_t *plan = calloc(1, sizeof(*plan));
	if (!plan)
		return false;
	atomic_init(&plan->busy, false);
	plan->limits = *limits;
	/* Every reservation consumes at least one aligned transfer word. */
	uint32_t count = limits->max_uploads < limits->staging_bytes / 4 ? limits->max_uploads : limits->staging_bytes / 4;
	plan->requests = calloc(count, sizeof(*plan->requests));
	plan->ranges   = calloc(count, sizeof(*plan->ranges));
	if (!plan->requests || !plan->ranges) {
		free(plan->ranges);
		free(plan->requests);
		free(plan);
		return false;
	}
	*ring = (vrx_gring_allocator_t){.uploads = plan};
	return true;
}

void vrx_gring_allocator_fini(vrx_gring_allocator_t *ring)
{
	if (ring->uploads) {
		free(ring->uploads->ranges);
		free(ring->uploads->requests);
		free(ring->uploads);
	}
	*ring = (vrx_gring_allocator_t){0};
}

bool vrx_gring_begin(vrx_gring_allocator_t *ring, uint32_t frame_index, void *mapped_base)
{
	if (!ring || !ring->uploads || frame_index >= VRX_FRAMES_IN_FLIGHT || !mapped_base)
		return false;
	uint64_t generation = vrx_next_generation();
	if (!generation)
		return false;
	ring->frame_index = frame_index;
	ring->generation  = generation;
	ring->mapped_base = mapped_base;
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i)
		ring->uploads->buffers[i] = vrx_frame_buffer(generation, i);
	ring->uploads->used     = (vrx_frame_usage_t){0};
	ring->uploads->revision = 0;
	ring->uploads->state    = VRX_MAPPED;
	return true;
}

static uint32_t align_offset(uint32_t offset, uint32_t alignment)
{
	/* A head never exceeds its capacity, a multiple of 256. */
	return (offset + alignment - 1) & ~(alignment - 1);
}

static bool reserve(vrx_gring_allocator_t *ring, vrx_buffer_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice)
{
	if (!ring || !ring->mapped_base || !slice || !bytes || !alignment ||
	    alignment > 256 || (alignment & (alignment - 1)))
		return false;
	if (alignment < 4)
		alignment = 4;
	vrx_upload_plan_t *plan = ring->uploads;
	if (((uintptr_t)ring->mapped_base & (alignment - 1)) || bytes > plan->limits.staging_bytes)
		return false;
	vrx_frame_arena_t arena;
	switch (usage) {
	case VRX_BUFFER_VERTEX:
		arena = VRX_FRAME_VERTEX;
		break;
	case VRX_BUFFER_INDEX:
		arena = VRX_FRAME_INDEX;
		break;
	case VRX_BUFFER_STORAGE:
		arena = VRX_FRAME_STORAGE;
		break;
	default:
		return false;
	}
	uint32_t capacity = vrx_frame_capacity(&plan->limits, arena);
	uint32_t size     = vrx_transfer_bytes(bytes);
	/* Reserve both heads and the request index in a single transaction.
	 * Payloads and the disjoint log entries are published by producer join. */
	while (atomic_exchange_explicit(&plan->busy, true, memory_order_acquire))
		;
	vrx_frame_usage_t *used = &plan->used;
	uint32_t           src  = align_offset(used->staging, alignment);
	uint32_t           dst  = align_offset(used->destination[arena], alignment);
	if (used->count == plan->limits.max_uploads ||
	    size > plan->limits.staging_bytes - src || size > capacity - dst) {
		atomic_store_explicit(&plan->busy, false, memory_order_release);
		return false;
	}
	uint32_t index           = used->count++;
	used->staging            = src + size;
	used->destination[arena] = dst + size;
	used->useful += bytes;
	atomic_store_explicit(&plan->busy, false, memory_order_release);

	dst += ring->frame_index * capacity;
	plan->requests[index] = (vrx_upload_request_t){arena, src, dst, bytes};
	uint8_t *ptr          = ring->mapped_base + src;
	if (size != bytes)
		memset(ptr + bytes, 0, size - bytes);
	*slice = (vrx_gring_slice_t){ptr, {plan->buffers[arena], dst, bytes}};
	return true;
}

bool vrx_gring_alloc(vrx_gring_allocator_t *ring, vrx_buffer_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice)
{
	return ring && ring->uploads && ring->uploads->state < VRX_SEALED && reserve(ring, usage, bytes, alignment, slice);
}

bool vrx_reserve_instances(vrx_gring_allocator_t *ring, uint32_t bytes, uint32_t *request)
{
	/* Only ordered assembly can reserve after sealing. Publish the exact
	 * request index to both gather and emission once reservation succeeds. */
	vrx_gring_slice_t table;
	if (ring->uploads->state != VRX_SEALED || !reserve(ring, VRX_BUFFER_STORAGE, bytes, 16, &table))
		return false;
	*request = ring->uploads->used.count - 1;
	return true;
}

void vrx_gring_get_usage(const vrx_gring_allocator_t *ring, uint32_t *requests, uint64_t *useful_bytes)
{
	*requests     = ring->uploads->used.count;
	*useful_bytes = ring->uploads->used.useful;
}
