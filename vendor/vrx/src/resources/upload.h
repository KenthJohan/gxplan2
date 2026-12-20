#pragma once

#include "vrx/vrx_transforms.h"
#include "vrx/vrx_logical.h"
#include <stdatomic.h>

#ifdef VRX_BENCH_CONTENTION
extern _Thread_local uint64_t vrx_failed_exchanges;
#endif

/* Private registry slots for the three partitioned allocations. */
typedef enum {
	VRX_FRAME_VERTEX,
	VRX_FRAME_INDEX,
	VRX_FRAME_STORAGE,
	VRX_FRAME_ARENAS
} vrx_frame_arena_t;

/* One logical source space and generation per plan. Arena plus generation
 * resolves the destination handle. Store useful lengths, including for
 * requests whose physical transfers need a zero tail. */
typedef struct {
	vrx_frame_arena_t arena;
	uint32_t          source_offset;
	uint32_t          destination_offset;
	uint32_t          bytes;
} vrx_upload_request_t;

typedef struct {
	uint32_t start, end;
} vrx_useful_range_t;

typedef struct {
	uint32_t staging;
	uint32_t destination[VRX_FRAME_ARENAS];
	uint32_t count;
	uint32_t useful;
} vrx_frame_usage_t;

/* Only the mapped and recording states accept producer reservations.
 * A failed compile returns to sealed, never to recording. */
typedef enum {
	VRX_MAPPED,
	VRX_RECORDING,
	VRX_SEALED,
	VRX_FROZEN
} vrx_frame_state_t;

/* For mirrored partitions only. Each optional mapping starts at storage
 * byte zero of this slot. Otherwise the source is the regular mapping. */
typedef struct {
	uint8_t *producers, *records;
} vrx_storage_maps_t;

/* Each logical transfer survives physical coalescing for independent checks.
 * Only the first request of a physical copy has nonzero emitted_bytes. */
typedef struct {
	vrx_buffer_slice_t source, destination;
	uint32_t           emitted_bytes;
	bool               join_previous;
} vrx_scheduled_copy_t;

typedef struct {
	vrx_color_attachment_t color;
	uint32_t               work, draws;
} vrx_scheduled_render_t;

typedef struct {
	vrx_dispatch_t     command;
	vrx_buffer_slice_t buffers[VRX_COMPUTE_BINDINGS];
} vrx_scheduled_dispatch_t;

typedef struct {
	vrx_work_kind_t kind;
	union {
		vrx_scheduled_copy_t     copy;
		vrx_scheduled_render_t   render;
		vrx_scheduled_dispatch_t dispatch;
	};
} vrx_operation_t;

struct vrx_upload_plan {
	vrx_storage_maps_t  storage[VRX_FRAMES_IN_FLIGHT];
	vrx_frame_limits_t  limits;
	vrx_buffer_handle_t buffers[VRX_FRAME_ARENAS];
	/* Full budgets mirror destination offsets in disjoint source partitions. */
	bool                  partitioned;
	uint32_t              source_base[VRX_FRAME_ARENAS];
	atomic_bool           busy;
	vrx_frame_usage_t     used, producers;
	vrx_upload_request_t *requests;
	/* Only the producer prefix may need a stable permutation. Compiler
	 * tables are already the final storage suffix in both orders. */
	uint32_t           *order;
	uint32_t            ordered;
	vrx_useful_range_t *ranges;
	uint32_t            range_start[VRX_FRAME_ARENAS], range_count[VRX_FRAME_ARENAS];
	uint64_t            revision;
	vrx_frame_state_t   state;
	vrx_operation_t    *operations;
	uint32_t            operation_count, operation_capacity, render_count;
	/* The final table claim certifies exactly one contiguous suffix. */
	uint32_t table_count, table_bytes;
	bool     graph;
	/* Active producer mappings at the corresponding source_base. */
	uint8_t *writers[VRX_FRAME_ARENAS];
};

static inline bool vrx_uploads_empty(const vrx_upload_plan_t *plan)
{
	return plan->graph && !plan->operation_count;
}

/* For joined producers in an active slot. The frame partition fits in
 * 32 bits in bytes, so an index below its base wraps beyond capacity. */
static inline bool vrx_matrix_owned(const vrx_transforms_t *t, uint32_t index)
{
	uint32_t relative = index - t->ring->frame_index * t->capacity;
	return relative < t->capacity && t->allocated[relative];
}

static inline uint8_t *vrx_record_address(const vrx_gring_allocator_t *ring, uint32_t source)
{
	const vrx_upload_plan_t *plan    = ring->uploads;
	uint8_t                 *records = plan->storage[ring->frame_index].records;
	return records ? records + (source - plan->source_base[VRX_FRAME_STORAGE]) : ring->mapped_base + source;
}

static inline uint32_t vrx_transfer_bytes(uint32_t bytes)
{
	return (bytes + 3u) & ~3u;
}

uint32_t            vrx_frame_capacity(const vrx_frame_limits_t *limits, vrx_frame_arena_t arena);
vrx_buffer_handle_t vrx_frame_buffer(uint64_t generation, vrx_frame_arena_t arena);

/* Joined producer snapshot, followed by a replaceable compiler suffix. */
typedef struct {
	uint32_t request, source, destination;
} vrx_reservation_t;
/* The compiler fills the reserved request slots with consecutive whole tables. */
bool     vrx_reserve_instances(vrx_gring_allocator_t *ring, uint32_t count, uint32_t bytes, vrx_reservation_t *base);
void     vrx_uploads_prepare(vrx_upload_plan_t *plan, bool index_ranges);
void     vrx_uploads_rollback(vrx_upload_plan_t *plan);
bool     vrx_uploads_freeze(vrx_upload_plan_t *plan, bool group);
uint64_t vrx_uploads_working_bytes(const vrx_upload_plan_t *plan);
bool     vrx_uploads_cover(const vrx_upload_plan_t *plan, vrx_frame_arena_t arena, vrx_buffer_slice_t slice);

static inline const vrx_upload_request_t *vrx_transfer_request(const vrx_upload_plan_t *plan, uint32_t i)
{
	return &plan->requests[i < plan->ordered ? plan->order[i] : i];
}

/* Consume exactly one physical copy from the frozen logical sequence. */
bool vrx_uploads_match(const vrx_gring_allocator_t *ring, uint32_t *next,
uint64_t generation, uint32_t source_offset, vrx_buffer_slice_t destination);
