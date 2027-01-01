#include "compute.h"

bool vrx_compute_groups(const vrx_compute_limits_t *limits, const uint32_t groups[3])
{
	for (unsigned i = 0; i < 3; ++i)
		if (!groups[i] || groups[i] > limits->groups[i])
			return false;
	return limits->invocations != 0;
}

/* Bind each writable allocation just once. SDL storage bindings name
 * entire buffers, even when the shader addresses only a few words. */
bool vrx_pin_dispatch(vrx_resources_t *resources, vrx_compute_registry_t *c,
const vrx_work_group_t *group, vrx_scheduled_dispatch_t *cmd)
{
	const vrx_dispatch_t *d = group->work->dispatch;
	if (!d || !d->pipeline.id || !vrx_compute_groups(&c->limits, d->groups))
		return false;
	unsigned slot = vrx_binding_slot(d->pipeline.id);
	if (c->pool.live[slot] != d->pipeline.id && !vrx_pool_matches(&c->pool, slot, d->pipeline.id))
		return false;
	unsigned reads = c->reads[slot], count = reads + c->writes[slot];
	if (group->access_count < count || group->access_count > count + c->writes[slot])
		return false;
	*cmd           = (vrx_scheduled_dispatch_t){.command = *d};
	unsigned prior = 0;
	for (unsigned i = 0; i < group->access_count; ++i) {
		const vrx_access_t *a     = group->accesses + i;
		bool                write = i >= reads && i < count;
		if (a->role != VRX_ACCESS_STORAGE || a->stage != VRX_STAGE_COMPUTE ||
		    (write ? (a->intent != VRX_WRITE && a->intent != VRX_WRITE_PREFIX) : a->intent != VRX_READ) || a->range.kind != VRX_BUFFER_RANGE)
			return false;
		vrx_buffer_slice_t slice = a->range.buffer;
		if (i >= count) {
			unsigned j = reads;
			while (j < count && cmd->buffers[j].buffer.id != slice.buffer.id)
				++j;
			if (j == count || (prior & (1u << j)) || cmd->buffers[j].byte_offset != slice.byte_offset ||
			    cmd->buffers[j].byte_size != slice.byte_size)
				return false;
			prior |= 1u << j;
			continue;
		}
		if (write)
			for (unsigned j = 0; j < i; ++j)
				if (cmd->buffers[j].buffer.id == slice.buffer.id)
					return false;
		if (!vrx_registry_pin_compute(resources, slice, c->limits.storage_bytes))
			return false;
		cmd->buffers[i] = slice;
	}
	vrx_pool_pin(&c->pool, slot);
	return true;
}
