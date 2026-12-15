#include "plan.h"

/* Cache a proof only within this snapshot, separately for each draw type.
 * Comparing fields excludes object padding and includes both generations. */
static bool geometry(const vrx_snapshot_t *snapshot, const vrx_geometry_t **last, const vrx_geometry_t *g, bool indexed)
{
	if (*last && vrx_same_geometry(*last, g))
		return true;
	if (!vrx_registry_geometry(snapshot, g, indexed))
		return false;
	*last = g;
	return true;
}

/* A useful storage interval may also contain untyped producer writes.
 * Only certify it once all its bytes belong to matrix allocations. */
static vrx_useful_range_t matrix_span(const vrx_upload_plan_t *plan, const vrx_transforms_t *transforms)
{
	if (plan->range_count[VRX_FRAME_STORAGE] == 1) {
		vrx_useful_range_t span = plan->ranges[plan->range_start[VRX_FRAME_STORAGE]];
		if ((span.start | span.end) % VRX_TRANSFORM_BYTES == 0 &&
		    vrx_transforms_valid(transforms, span.start / VRX_TRANSFORM_BYTES, (span.end - span.start) / VRX_TRANSFORM_BYTES))
			return span;
	}
	return (vrx_useful_range_t){0};
}

static bool matrices(const vrx_upload_plan_t *plan, const vrx_transforms_t *transforms,
vrx_useful_range_t span, const vrx_indexed_packet_t *draw)
{
	uint32_t offset = draw->matrix_offset, bytes = draw->matrix_bytes;
	if ((offset | bytes) % VRX_TRANSFORM_BYTES || draw->instance_count > bytes / VRX_TRANSFORM_BYTES)
		return false;
	if (span.end)
		return offset >= span.start && (uint64_t)offset + bytes <= span.end;
	vrx_buffer_slice_t slice = {plan->buffers[VRX_FRAME_STORAGE], offset, bytes};
	return vrx_uploads_cover(plan, VRX_FRAME_STORAGE, slice) &&
	       vrx_transforms_valid(transforms, offset / VRX_TRANSFORM_BYTES, bytes / VRX_TRANSFORM_BYTES);
}

vrx_validation_t vrx_validation(const vrx_snapshot_t *snapshot, const vrx_transforms_t *transforms)
{
	return (vrx_validation_t){snapshot, transforms, matrix_span(snapshot->uploads, transforms)};
}

bool vrx_validate_packets(const vrx_entry_t *entries, size_t count, const vrx_validation_t *validation, bool *shared_indexed)
{
	const vrx_geometry_t *indexed = NULL, *array = NULL;

	const vrx_snapshot_t   *snapshot   = validation->snapshot;
	const vrx_transforms_t *transforms = validation->transforms;
	uint32_t                limit      = snapshot->device.max_instances;
	vrx_useful_range_t      span       = validation->span;
	for (size_t i = 0; i < count; ++i) {
		const vrx_packet_t *packet = entries[i].packet;
		if (packet->tag == VRX_ARRAY) {
			const vrx_gcmd_array_t *draw = vrx_payload(packet);
			if (!draw->instance_count || draw->instance_count > limit || !geometry(snapshot, &array, &draw->geometry, false))
				return false;
		} else {
			const vrx_indexed_packet_t *draw = vrx_payload(packet);

			if (!draw->instance_count || (draw->instance_count > limit && !vrx_divisible(packet, draw)) ||
			    (draw->flags & ~(VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS)) ||
			    !geometry(snapshot, &indexed, &draw->geometry, true) ||
			    !matrices(snapshot->uploads, transforms, span, draw))
				return false;
		}
	}
	/* The cache advances on every mismatch, including a return to
	 * the first geometry. A pointer still at packet zero proves all match. */
	*shared_indexed = indexed && !array && indexed == &((const vrx_indexed_packet_t *)vrx_payload(entries[0].packet))->geometry;
	return true;
}
