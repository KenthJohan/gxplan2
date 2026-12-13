#pragma once

#include "vrx/vrx_gring.h"
#include <stdatomic.h>

/* Private registry slots for the three partitioned allocations. */
typedef enum {
	VRX_FRAME_VERTEX,
	VRX_FRAME_INDEX,
	VRX_FRAME_STORAGE,
	VRX_FRAME_ARENAS
} vrx_frame_arena_t;

/* A single mapping and one generation per plan. Arena plus generation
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

struct vrx_upload_plan {
	vrx_frame_limits_t    limits;
	vrx_buffer_handle_t   buffers[VRX_FRAME_ARENAS];
	atomic_bool           busy;
	vrx_frame_usage_t     used, producers;
	vrx_upload_request_t *requests;
	vrx_useful_range_t   *ranges;
	uint32_t              range_start[VRX_FRAME_ARENAS], range_count[VRX_FRAME_ARENAS];
	uint64_t              revision;
	vrx_frame_state_t     state;
};

static inline uint32_t vrx_transfer_bytes(uint32_t bytes)
{
	return (bytes + 3u) & ~3u;
}

uint32_t            vrx_frame_capacity(const vrx_frame_limits_t *limits, vrx_frame_arena_t arena);
vrx_buffer_handle_t vrx_frame_buffer(uint64_t generation, vrx_frame_arena_t arena);

/* Joined producer snapshot, followed by a replaceable compiler suffix. */
bool     vrx_reserve_instances(vrx_gring_allocator_t *ring, uint32_t bytes, vrx_gring_slice_t *slice);
void     vrx_uploads_prepare(vrx_upload_plan_t *plan, bool index_ranges);
void     vrx_uploads_rollback(vrx_upload_plan_t *plan);
bool     vrx_uploads_freeze(vrx_upload_plan_t *plan);
uint64_t vrx_uploads_working_bytes(const vrx_upload_plan_t *plan);
bool     vrx_uploads_cover(const vrx_upload_plan_t *plan, vrx_frame_arena_t arena, vrx_buffer_slice_t slice);

/* Consume exactly one physical copy from the frozen logical sequence. */
bool vrx_uploads_match(const vrx_gring_allocator_t *ring, uint32_t *next,
uint64_t generation, uint32_t source_offset, vrx_buffer_slice_t destination);
