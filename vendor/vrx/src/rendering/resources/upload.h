#pragma once

#include "vrx/vrx_gring.h"
#include "vrx/vrx_geometry.h"
#include "vrx/vrx_logical.h"
#include <stdatomic.h>

#ifdef VRX_BENCH_CONTENTION
extern _Thread_local uint64_t vrx_failed_exchanges;
#endif

/* Each frame owner needs at least four bytes in one of three uint32
 * partitions. The upper half of the 30-bit owner space names pinned tables. */
enum { VRX_BUFFER_SLOTS = 32,
	VRX_RESIDENT_OWNER  = 1u << 29 };
typedef struct {
	vrx_buffer_handle_t handle;
	vrx_layout_t        layout;
	uint32_t            count;
	const uint32_t     *generations;
} vrx_table_binding_t;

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

/* Sparse column of the original request log, sorted by storage offset.
 * Only instance reservations carry a shader contract. The request keeps
 * the useful length, both offsets and its generation via the active plan. */
typedef struct {
	uint32_t     request;
	vrx_layout_t layout;
} vrx_instance_owner_t;

/* A single pipeline and immutable generation own the cache. */
typedef struct {
	uint32_t            id, start, end;
	vrx_buffer_handle_t binding; /* Zero during compilation. Reset on each T2 payload bind. */
} vrx_owner_cache_t;

/* In ordered input space. Splitting one packet creates no extra entries. */
typedef struct {
	uint32_t owner : 30;
	uint32_t logical : 1;
	uint32_t count, first, sequence;
} vrx_selection_t;
_Static_assert(sizeof(vrx_selection_t) == 16, "one selection per live indexed packet");

/* Effective draw state for graphs and explicit schedules spanning windows. */
typedef struct {
	vrx_geometry_t geometry;
	uint32_t       instances;
	uint16_t       pipeline, material;
} vrx_frozen_draw_t;

typedef struct {
	vrx_buffer_slice_t arguments, records; /* Zero records for CPU-generated arguments. */
	union {
		uint32_t            source;
		vrx_indirect_mode_t mode;
	};
	uint32_t draw;
} vrx_indirect_source_t;

typedef struct {
	uint32_t owners;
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
	vrx_color_attachment_t color;  /* Physical actions at pass start. */
	uint32_t               target; /* Graph transient index, zero for frame color. */
	uint32_t               work, draws;
	uint32_t               selection_end; /* Exclusive end in ordered indexed inputs, independent of draws. */
	bool                   continuation;  /* Requires a group marker inside the preceding pass. */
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

typedef struct {
	vrx_color_attachment_t color;
	uint32_t               target, first_phase, phase_count;
} vrx_pass_t;

typedef struct {
	uint32_t draws, selection_end;
} vrx_pass_boundary_t;

struct vrx_upload_plan {
	/* The backend retains the copied schedule through sealed retries. */
	vrx_pass_t          passes[256];
	vrx_pass_boundary_t boundaries[256];
	bool                check_draws;
	vrx_storage_maps_t  storage[VRX_FRAMES_IN_FLIGHT];
	vrx_frame_limits_t  limits;
	vrx_buffer_handle_t buffers[VRX_FRAME_ARENAS];
	/* Quotas bound slot-relative offsets. GPU slot strides stay immutable. */
	bool                   partitioned;
	uint32_t               source_base[VRX_FRAME_ARENAS];
	uint32_t               capacity[VRX_FRAME_ARENAS];
	atomic_bool            busy;
	vrx_frame_usage_t      used, producers;
	vrx_upload_request_t  *requests;
	vrx_instance_owner_t  *owners;
	vrx_table_binding_t    tables[VRX_BUFFER_SLOTS];
	vrx_selection_t       *selections;
	uint32_t               selection_count, selection_capacity;
	vrx_frozen_draw_t     *draws;
	uint32_t               draw_count, draw_capacity;
	vrx_indirect_source_t *indirect;
	uint32_t               indirect_count;
	size_t                 indirect_capacity;
	/* One recorded matrix per checked array draw, including repeats. */
	float (*models)[16];
	uint32_t model_count, model_capacity;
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

static inline size_t vrx_frozen_draw_capacity_bytes(const vrx_upload_plan_t *plan)
{
	return plan->indirect_capacity * sizeof(*plan->indirect) + plan->draw_capacity * sizeof(*plan->draws) + plan->model_capacity * sizeof(*plan->models);
}

static inline bool vrx_uploads_empty(const vrx_upload_plan_t *plan)
{
	return plan->graph && !plan->operation_count;
}

static inline bool vrx_alignment_valid(uint32_t a)
{
	return a && a <= 256 && !(a & (a - 1));
}

/* An all-zero layout declares an array pipeline. */
static inline bool vrx_pipeline_layout(vrx_layout_t layout)
{
	if (!layout.id)
		return !layout.stride && !layout.alignment;
	return layout.stride && vrx_alignment_valid(layout.alignment) && !(layout.stride & (layout.alignment - 1));
}

static inline vrx_buffer_handle_t vrx_payload_buffer(const vrx_upload_plan_t *plan, uint32_t id)
{
	return id & VRX_RESIDENT_OWNER ? plan->tables[id - VRX_RESIDENT_OWNER].handle : plan->buffers[VRX_FRAME_STORAGE];
}

/* Frame reservations all bind frame storage. Pinned tables are distinct. */
static inline uint32_t vrx_payload_class(uint32_t owner)
{
	return owner & VRX_RESIDENT_OWNER ? owner : 0;
}

/* Resolve the whole typed owner. A generated draw authorizes this
 * range once. Host records additionally validate each address below. */
static inline bool vrx_resolve_owner(const vrx_upload_plan_t *plan, vrx_layout_t layout,
uint32_t id, vrx_owner_cache_t *cache)
{
	if (id & VRX_RESIDENT_OWNER) {
		uint32_t slot = id - VRX_RESIDENT_OWNER;
		if (slot >= VRX_BUFFER_SLOTS)
			return false;
		const vrx_table_binding_t *t = &plan->tables[slot];
		if (!t->handle.id || t->layout.id != layout.id || t->layout.stride != layout.stride || t->layout.alignment != layout.alignment)
			return false;
		*cache = (vrx_owner_cache_t){id, 0, t->count * layout.stride, cache->binding};
	} else {
		if (id - 1 >= plan->used.owners)
			return false;
		const vrx_instance_owner_t *owner  = plan->owners + (id - 1);
		vrx_layout_t                actual = owner->layout;
		if (actual.id != layout.id || actual.stride != layout.stride || actual.alignment != layout.alignment)
			return false;
		const vrx_upload_request_t *r = plan->requests + owner->request;
		*cache                        = (vrx_owner_cache_t){id, r->destination_offset, r->destination_offset + r->bytes, cache->binding};
	}
	if (cache->binding.id && cache->binding.id != vrx_payload_buffer(plan, id).id) {
		cache->id = 0;
		return false;
	}
	return true;
}

static inline bool vrx_instance_range(const vrx_upload_plan_t *plan, vrx_layout_t layout,
uint32_t id, uint32_t offset, vrx_owner_cache_t *cache)
{
	if (cache->id != id && !vrx_resolve_owner(plan, layout, id, cache))
		return false;
	return offset >= cache->start && offset < cache->end && (offset - cache->start) % layout.stride == 0;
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

typedef enum {
	VRX_QUOTA_ACCEPTED,
	VRX_QUOTA_REJECTED,
	VRX_QUOTA_ERROR
} vrx_quota_result_t;

/* Coordinator only, before handing out any producer slices on a shared mapping. */
vrx_quota_result_t vrx_partition_uploads(vrx_gring_allocator_t *ring, const uint32_t bounds[VRX_FRAME_ARENAS], bool adaptive);
uint32_t           vrx_uploads_occupied(const vrx_upload_plan_t *plan);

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
