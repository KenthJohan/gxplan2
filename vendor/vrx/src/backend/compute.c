#include "internal.h"
#include <string.h>

/* The WorkgroupSize built-in overrides LocalSize. glslc emits both.
 * Require three ordinary scalar constants, rejecting specialization. The
 * instruction boundaries up to the composite have already been checked. */
static bool literal_size(const uint32_t *p, const uint32_t *composite, const uint32_t local[3])
{
	enum { OP_CONSTANT = 43 };
	unsigned matched = 0;
	for (; p < composite; p += p[0] >> 16) {
		if ((p[0] & 65535) != OP_CONSTANT || p[0] >> 16 != 4)
			continue;
		for (unsigned j = 0; j < 3; ++j)
			if (p[2] == composite[3 + j] && p[3] == local[j])
				matched |= 1u << j;
	}
	return matched == 7;
}

/* Read the size that the device will actually execute. The common profile
 * accepts a single GLCompute entry point and literal LocalSize only. */
static bool workgroup(const vrx_compute_desc_t *d, const vrx_compute_limits_t *limits, uint32_t local[3])
{
	enum { OP_ENTRY_POINT     = 15,
		OP_EXECUTION_MODE     = 16,
		OP_CONSTANT_COMPOSITE = 44,
		OP_DECORATE           = 71,
		BUILT_IN              = 11,
		WORKGROUP_SIZE        = 25,
		GL_COMPUTE            = 5,
		LOCAL_SIZE            = 17 };
	size_t words = d->code_bytes / 4;
	if (!d->code || d->code_bytes % 4 || words < 5 || d->code[0] != 0x07230203)
		return false;
	uint32_t        entry = 0, builtin = 0;
	const uint32_t *composite = NULL;
	bool            found     = false;
	for (size_t i = 5; i < words;) {
		const uint32_t *p = d->code + i;
		uint32_t        n = p[0] >> 16, op = p[0] & 65535;
		if (!n || n > words - i)
			return false;
		if (op == OP_DECORATE && n == 4 && p[2] == BUILT_IN && p[3] == WORKGROUP_SIZE) {
			if (builtin || !p[1])
				return false;
			builtin = p[1];
		}
		if (op == OP_CONSTANT_COMPOSITE && n == 6 && p[2] == builtin)
			composite = p;
		if (op == OP_ENTRY_POINT) {
			if (entry || n < 5 || p[1] != GL_COMPUTE || !p[2] || memcmp(p + 3, "main", 5))
				return false;
			entry = p[2];
		}
		if (op == OP_EXECUTION_MODE && n >= 3 && p[2] == LOCAL_SIZE) {
			if (found || !entry || n != 6 || p[1] != entry)
				return false;
			uint32_t budget = limits->invocations;
			for (unsigned j = 0; j < 3; ++j) {
				local[j] = p[3 + j];
				if (!local[j] || local[j] > limits->local[j] || local[j] > budget)
					return false;
				budget /= local[j];
			}
			found = true;
		}
		i += n;
	}
	return found && (!builtin || (composite && literal_size(d->code + 5, composite, local)));
}

bool vrx_backend_compute_pipeline(vrx_backend_t *b, const vrx_compute_desc_t *d, vrx_compute_handle_t *out)
{
	vrx_backend_state_t    *s = b->state;
	vrx_compute_registry_t *c = &s->compute;
	uint32_t                local[3];
	if (b->ring.mapped_base || s->recovery != VRX_READY || !d || !out || !d->writes ||
	    d->writes > VRX_COMPUTE_BINDINGS || d->reads > VRX_COMPUTE_BINDINGS - d->writes ||
	    !workgroup(d, &c->limits, local))
		return s->ops->error("Unsupported VRX compute pipeline, workgroup or device");
	void *native = s->ops->create_compute(s, d, local);
	if (!native)
		return false;
	uint64_t id = vrx_pool_register(&c->pool, native, NULL);
	if (!id) {
		s->ops->destroy_compute(s, native);
		return s->ops->error("VRX compute registration failed");
	}
	unsigned i   = vrx_binding_slot(id);
	c->reads[i]  = d->reads;
	c->writes[i] = d->writes;
	out->id      = id;
	return true;
}

bool vrx_backend_release_compute(vrx_backend_t *b, vrx_compute_handle_t pipeline)
{
	return vrx_pool_release(&b->state->compute.pool, pipeline.id);
}

bool vrx_check_dispatch(const vrx_snapshot_t *s, const vrx_t2cmd_dispatch_t *cmd, const vrx_scheduled_dispatch_t *expected, uint32_t *buffers, uint32_t *writes)
{
	const vrx_compute_registry_t *c    = s->device.compute;
	unsigned                      slot = vrx_binding_slot(cmd->pipeline.id);
	if (cmd->pipeline.id != expected->command.pipeline.id ||
	    memcmp(cmd->groups, expected->command.groups, sizeof(cmd->groups)) ||
	    memcmp(cmd->buffers, expected->buffers, sizeof(cmd->buffers)) ||
	    !vrx_pool_matches(&c->pool, slot, cmd->pipeline.id) || !vrx_compute_groups(&c->limits, cmd->groups))
		return false;
	for (unsigned i = 0; i < c->reads[slot] + c->writes[slot]; ++i) {
		vrx_buffer_slice_t slice = cmd->buffers[i];
		if (!vrx_registry_compute(s, slice, c->limits.storage_bytes))
			return false;
		*buffers |= vrx_buffer_pin(slice.buffer);
		if (i >= c->reads[slot] && vrx_buffer_pin(slice.buffer))
			++writes[slice.buffer.id & 255u];
	}
	return true;
}

vrx_compute_ranges_t vrx_compute_ranges(const vrx_t2cmd_dispatch_t *cmd)
{
	vrx_compute_ranges_t ranges;
	for (unsigned i = 0; i < VRX_COMPUTE_BINDINGS; ++i) {
		ranges.first[i] = cmd->buffers[i].byte_offset / 4;
		ranges.count[i] = cmd->buffers[i].byte_size / 4;
	}
	return ranges;
}
