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

bool vrx_validate_packets(const vrx_entry_t *entries, size_t count, const vrx_snapshot_t *snapshot, bool *shared_indexed)
{
	const vrx_geometry_t *indexed = NULL, *array = NULL;
	const vrx_device_t   *device   = &snapshot->device;
	uint32_t              limit    = device->max_instances;
	uint32_t              pipeline = UINT32_MAX;
	vrx_pipeline_inputs_t inputs   = {0};
	vrx_useful_range_t    owner    = {0};
	for (size_t i = 0; i < count; ++i) {
		const vrx_packet_t *packet = entries[i].packet;
		if (packet->tag == VRX_ARRAY) {
			const vrx_gcmd_array_t *draw = vrx_payload(packet);
			if (!draw->instance_count || draw->instance_count > limit || !geometry(snapshot, &array, &draw->geometry, false))
				return false;
		} else {
			const vrx_indexed_packet_t *draw = vrx_payload(packet);

			if (pipeline != packet->pipeline) {
				pipeline = packet->pipeline;
				if (!device->pipeline(device->context, pipeline, &inputs) || !inputs.instances.id)
					return false;
				owner = (vrx_useful_range_t){0};
			}
			uint32_t offset = draw->instance_offset, bytes = draw->instance_bytes;
			if (!draw->instance_count || (draw->instance_count > limit && !vrx_divisible(packet, draw)) ||
			    (draw->flags & ~(VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS)) ||
			    !geometry(snapshot, &indexed, &draw->geometry, true) ||
			    (offset | bytes) % VRX_TRANSFORM_BYTES || draw->instance_count > bytes / VRX_TRANSFORM_BYTES ||
			    ((offset < owner.start || offset >= owner.end) && !vrx_instance_range(snapshot->uploads, inputs.instances, offset, &owner)) ||
			    bytes > owner.end - offset)
				return false;
		}
	}
	/* The cache advances on every mismatch, including a return to
	 * the first geometry. A pointer still at packet zero proves all match. */
	*shared_indexed = indexed && !array && indexed == &((const vrx_indexed_packet_t *)vrx_payload(entries[0].packet))->geometry;
	return true;
}
