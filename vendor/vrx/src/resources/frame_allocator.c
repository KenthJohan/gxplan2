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
	if ((uint64_t)limits->vertex_bytes + limits->index_bytes + limits->storage_bytes <= limits->staging_bytes) {
		plan->partitioned                    = true;
		plan->source_base[VRX_FRAME_INDEX]   = limits->vertex_bytes;
		plan->source_base[VRX_FRAME_STORAGE] = limits->vertex_bytes + limits->index_bytes;
		plan->order                          = calloc(count, sizeof(*plan->order));
	}
	if (!plan->requests || !plan->ranges || (plan->partitioned && !plan->order)) {
		free(plan->order);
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
		free(ring->uploads->renders);
		free(ring->uploads->scheduled);
		free(ring->uploads->order);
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
	ring->frame_index       = frame_index;
	ring->generation        = generation;
	ring->mapped_base       = mapped_base;
	vrx_upload_plan_t *plan = ring->uploads;
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i) {
		plan->buffers[i] = vrx_frame_buffer(generation, i);
		plan->writers[i] = ring->mapped_base + plan->source_base[i];
	}
	if (plan->storage[frame_index].producers)
		plan->writers[VRX_FRAME_STORAGE] = plan->storage[frame_index].producers;
	plan->used     = (vrx_frame_usage_t){0};
	plan->revision = 0;
	plan->state    = VRX_MAPPED;
	return true;
}

static uint32_t align_offset(uint32_t offset, uint32_t alignment)
{
	/* A head never exceeds its capacity, a multiple of 256. */
	return (offset + alignment - 1) & ~(alignment - 1);
}

/* Called with exclusive ownership, either under the producer lock or
 * after sealing. Capacity includes gaps, useful bytes exclude them. */
static inline bool claim(vrx_upload_plan_t *plan, vrx_frame_arena_t arena, uint32_t capacity,
uint32_t alignment, uint32_t count, uint32_t span, uint32_t useful, vrx_reservation_t *base)
{
	vrx_frame_usage_t *used = &plan->used;
	uint32_t           dst  = align_offset(used->destination[arena], alignment);
	uint32_t           src  = plan->partitioned ? plan->source_base[arena] + dst : align_offset(used->staging, alignment);
	if (count > plan->limits.max_uploads - used->count || span > plan->limits.staging_bytes - src || span > capacity - dst)
		return false;
	*base = (vrx_reservation_t){used->count, src, dst};
	used->count += count;
	if (used->staging < src + span)
		used->staging = src + span;
	used->destination[arena] = dst + span;
	used->useful += useful;
	return true;
}

#ifdef VRX_BENCH_CONTENTION
_Thread_local uint64_t vrx_failed_exchanges;
#endif

/* Specialize the single-slice path so block arithmetic and the
 * per-element loop cost nothing for individual reservations. */
static inline __attribute__((always_inline)) bool reserve(vrx_gring_allocator_t *ring, vrx_buffer_usage_t usage, uint32_t count,
uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice, uint32_t *step)
{
	if (!ring || !ring->mapped_base || !slice || !count || !bytes || !alignment ||
	    alignment > 256 || (alignment & (alignment - 1)))
		return false;
	if (alignment < 4)
		alignment = 4;
	vrx_upload_plan_t *plan = ring->uploads;
	if (bytes > plan->limits.staging_bytes)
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
	uint8_t *writer = plan->writers[arena];
	if ((uintptr_t)writer & (alignment - 1))
		return false;
	uint32_t capacity = vrx_frame_capacity(&plan->limits, arena);
	uint32_t size     = vrx_transfer_bytes(bytes);
	uint32_t stride   = align_offset(size, alignment);
	uint64_t extent   = (uint64_t)(count - 1) * stride + size;
	if (extent > UINT32_MAX)
		return false;
	uint32_t span = (uint32_t)extent;
	/* Reserve both heads and the request index in a single transaction.
	 * Payloads and the disjoint log entries are published by producer join. */
	while (atomic_exchange_explicit(&plan->busy, true, memory_order_acquire)) {
#ifdef VRX_BENCH_CONTENTION
		++vrx_failed_exchanges;
#endif
	}
	vrx_reservation_t base;
	bool              ok = claim(plan, arena, capacity, alignment, count, span, count * bytes, &base);
	atomic_store_explicit(&plan->busy, false, memory_order_release);
	if (!ok)
		return false;
	uint32_t src = base.source, dst = base.destination + ring->frame_index * capacity, index = base.request;
	uint8_t *ptr = writer + (src - plan->source_base[arena]);
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t offset           = i * stride;
		plan->requests[index + i] = (vrx_upload_request_t){arena, src + offset, dst + offset, bytes};
		/* Initialize the final owned transfer word before publishing the
		 * slice. The producer overwrites its useful prefix. */
		if (size != bytes)
			memset(ptr + offset + size - 4, 0, 4);
	}
	if (step)
		*step = stride;
	*slice = (vrx_gring_slice_t){ptr, {plan->buffers[arena], dst, bytes}, index};
	return true;
}

bool vrx_gring_alloc(vrx_gring_allocator_t *ring, vrx_buffer_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *slice)
{
	return ring && ring->uploads && ring->uploads->state < VRX_SEALED && reserve(ring, usage, 1, bytes, alignment, slice, NULL);
}

bool vrx_gring_alloc_block(vrx_gring_allocator_t *ring, vrx_buffer_usage_t usage, uint32_t count,
uint32_t bytes, uint32_t alignment, vrx_gring_block_t *block)
{
	return ring && ring->uploads && ring->uploads->state < VRX_SEALED && block &&
	       reserve(ring, usage, count, bytes, alignment, &block->first, &block->stride);
}

bool vrx_reserve_instances(vrx_gring_allocator_t *ring, uint32_t count, uint32_t bytes, vrx_reservation_t *base)
{
	vrx_upload_plan_t *plan     = ring->uploads;
	uint32_t           capacity = plan->limits.storage_bytes;
	if (plan->state != VRX_SEALED || !count || count > bytes / 16 || bytes % 16 || ((uintptr_t)vrx_record_address(ring, plan->source_base[VRX_FRAME_STORAGE]) & 15))
		return false;
	if (!claim(plan, VRX_FRAME_STORAGE, capacity, 16, count, bytes, bytes, base))
		return false;
	base->destination += ring->frame_index * capacity;
	/* Only the last claim is a certified contiguous suffix. Earlier
	 * independent claims remain ordinary individually checked requests. */
	plan->table_count = count;
	plan->table_bytes = bytes;
	return true;
}

void vrx_gring_get_usage(const vrx_gring_allocator_t *ring, uint32_t *requests, uint64_t *useful_bytes)
{
	*requests     = ring->uploads->used.count;
	*useful_bytes = ring->uploads->used.useful;
}
