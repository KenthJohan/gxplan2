#pragma once
#include "schedule.h"
#include "coalesce.h"
#include "../resources/registry.h"

/* [first,end) is phase-local. The first immutable packet supplies all
 * bindings. skip and instances select a contiguous span in expanded order.
 * Only ordered allocation fills request. Arrays use UINT32_MAX. */
typedef struct {
	uint32_t first, end, skip, instances, request;
} vrx_batch_t;
typedef struct {
	vrx_entry_t      *entries, *scratch;
	uint32_t          count;
	vrx_phase_order_t order;
	vrx_batch_t      *batches;
	size_t            used, capacity;
	uint32_t          combined;
	uint32_t          table_bytes, tables;
} vrx_phase_plan_t;

typedef struct vrx_workspace {
	vrx_schedule_t    schedule;
	vrx_phase_plan_t *phases;
	uint32_t          capacity;
	vrx_copy_plan_t   copies;
} vrx_workspace_t;

typedef struct {
	const vrx_snapshot_t *snapshot;
	vrx_compile_mode_t    mode;
	bool                  has_boundaries, has_depth, multiple_phases;
	/* Only pipeline and material remain to compare inside each interval. */
	bool state_batches;
} vrx_inputs_t;

enum { VRX_MAX_JOBS = 8 };

/* Validation and instance jobs divide the total packet count. Phase jobs
 * use packets outside the busiest lane. Emission counts planned draws.
 * Zero forces dispatch in tests. */
typedef struct {
	uint32_t validate, order, batch, instances, emit, emit_workers;
} vrx_thresholds_t;
extern const vrx_thresholds_t vrx_parallel_thresholds;

bool vrx_compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_compile_mode_t mode,
const vrx_executor_t *executor, vrx_thresholds_t thresholds);

/* One immutable coverage proof for all slices of the same snapshot. */
typedef struct {
	const vrx_snapshot_t   *snapshot;
	const vrx_transforms_t *transforms;
	vrx_useful_range_t      span;
} vrx_validation_t;
vrx_validation_t vrx_validation(const vrx_snapshot_t *snapshot, const vrx_transforms_t *transforms);
bool             vrx_validate_packets(const vrx_entry_t *entries, size_t count, const vrx_validation_t *validation, bool *shared_indexed);
/* A job may exchange its two spans. Downstream jobs use the plan, never the gather buffer. */
bool vrx_sequence(vrx_phase_plan_t *phase, uint64_t *varying);
bool vrx_order_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs);
bool vrx_batch_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs);
bool vrx_allocate_tables(vrx_workspace_t *workspace, vrx_gring_allocator_t *ring, vrx_compile_stats_t *stats);
/* Packet range in scheduled phase order. A single indexed record per packet permits arbitrary cuts. */
bool vrx_gather_instances(const vrx_workspace_t *w, const vrx_transforms_t *transforms, uint32_t first, uint32_t end);
bool vrx_emit(vrx_t2cmd_list_t *list, const vrx_snapshot_t *snapshot, const vrx_executor_t *executor);

/* Prefix offsets and growable writes share the same size domain. */
static inline bool vrx_t2_add_size(size_t *total, size_t bytes)
{
	if (bytes > SIZE_MAX - *total)
		return false;
	*total += bytes;
	return true;
}

static inline bool vrx_same_slice(vrx_buffer_slice_t a, vrx_buffer_slice_t b)
{
	return a.buffer.id == b.buffer.id && a.byte_offset == b.byte_offset && a.byte_size == b.byte_size;
}

static inline bool vrx_divisible(const vrx_packet_t *packet, const vrx_indexed_packet_t *draw)
{
	return (draw->flags & VRX_GCMD_INDEXED_BATCHABLE) && !(packet->flags & VRX_SIDE_EFFECT);
}

static inline bool vrx_same_geometry(const vrx_geometry_t *g, const vrx_geometry_t *h)
{
	return vrx_same_slice(g->vertices, h->vertices) && vrx_same_slice(g->indices, h->indices) &&
	       g->vertex_stride == h->vertex_stride && g->index_format == h->index_format && g->count == h->count;
}
