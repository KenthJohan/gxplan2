#pragma once

#include "vrx/vrx_geometry.h"
#include "upload.h"

#include "../backend/device.h"

enum {
	VRX_SLOT_BITS       = 8,
	VRX_TRANSIENT_LIMIT = (1u << VRX_SLOT_BITS) - VRX_BUFFER_SLOTS
};
typedef struct {
	vrx_buffer_handle_t handle;
	uint32_t            bytes;
	vrx_buffer_usage_t  usage;
} vrx_resolved_buffer_t;
struct vrx_transient_frame;
typedef struct {
	const struct vrx_transient_frame *transients;
	vrx_resolved_buffer_t             buffers[VRX_BUFFER_SLOTS];
	const vrx_upload_plan_t          *uploads;
	vrx_device_t                      device;
} vrx_snapshot_t;

vrx_clock_t vrx_registry_clock(const vrx_resources_t *resources);
void        vrx_registry_resolve(const vrx_resources_t *resources, vrx_snapshot_t *out);

vrx_resources_t *vrx_registry_create(vrx_buffer_ops_t ops, const vrx_gring_allocator_t *ring);
void             vrx_registry_destroy(vrx_resources_t *resources);
bool             vrx_registry_import(vrx_resources_t *resources, void *native, void (*forget)(void *), const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/* One recording at a time, multiple independent submitted frame slots. */
uint64_t                    vrx_next_generation(void);
void                        vrx_registry_begin(vrx_resources_t *resources, vrx_device_t device);
void                        vrx_registry_end(vrx_resources_t *resources, uint32_t submitted, const uint32_t *writes, bool retain, bool publish);
struct vrx_transient_frame *vrx_registry_transients(vrx_resources_t *resources, uint32_t slot);
const vrx_buffer_ops_t     *vrx_registry_ops(const vrx_resources_t *resources);

/* Only registry allocations participate in the persistent pin mask. */
static inline uint32_t vrx_buffer_pin(vrx_buffer_handle_t handle)
{
	unsigned slot = handle.id & 255u;
	return slot < VRX_BUFFER_SLOTS ? 1u << slot : 0;
}
void vrx_registry_complete(vrx_resources_t *resources, uint32_t slot);
bool vrx_registry_active(const vrx_resources_t *resources, const vrx_gring_allocator_t *ring, uint64_t generation);

/* Pin only live identities. Validation and replay use the pinned snapshot. */
bool                       vrx_registry_set_table(vrx_resources_t *, vrx_buffer_handle_t, vrx_layout_t, uint32_t, const uint32_t *, bool initialized);
const vrx_table_binding_t *vrx_registry_table(const vrx_resources_t *, vrx_buffer_handle_t, bool pinned);
bool                       vrx_registry_baseline(vrx_resources_t *, vrx_buffer_handle_t, uint64_t *revision);
void                       vrx_registry_update(vrx_resources_t *, vrx_buffer_handle_t, uint64_t revision, uint32_t writes);
bool                       vrx_registry_pin_resident(vrx_resources_t *resources, const vrx_buffer_handle_t *handles, unsigned count);
bool                       vrx_registry_pin(vrx_resources_t *resources, uint64_t generation, const vrx_geometry_t *geometry,
                      const vrx_buffer_slice_t *instances);
bool                       vrx_registry_gpu_range(const vrx_resources_t *resources, vrx_buffer_slice_t slice);
bool                       vrx_registry_pin_compute(vrx_resources_t *, vrx_buffer_slice_t, uint32_t limit);
bool                       vrx_registry_compute(const vrx_snapshot_t *, vrx_buffer_slice_t, uint32_t limit);
bool                       vrx_registry_pin_copy(vrx_resources_t *resources, vrx_buffer_slice_t source, vrx_buffer_slice_t destination);
bool                       vrx_registry_records(const vrx_snapshot_t *, vrx_buffer_slice_t);
bool                       vrx_registry_indirect(const vrx_snapshot_t *, vrx_buffer_slice_t);
bool                       vrx_registry_transfer(const vrx_snapshot_t *snapshot, vrx_buffer_slice_t slice);
bool                       vrx_registry_binding(const vrx_snapshot_t *snapshot, vrx_buffer_slice_t slice,
                      uint32_t element_size, vrx_buffer_usage_t usage);
bool                       vrx_registry_geometry(const vrx_snapshot_t *snapshot, const vrx_geometry_t *geometry, bool indexed);
void                      *vrx_registry_frame(const vrx_resources_t *resources, vrx_frame_arena_t arena);
void                      *vrx_registry_native(const vrx_resources_t *resources, vrx_buffer_handle_t buffer);
