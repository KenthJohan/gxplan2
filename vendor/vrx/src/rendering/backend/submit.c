#include "internal.h"

vrx_capabilities_t vrx_backend_capabilities(const vrx_backend_t *b)
{
	return b->state->caps;
}

static bool supported(const vrx_backend_t *b)
{
	const vrx_backend_state_t *s = b->state;
	if (!b->max_instances_per_draw || b->max_instances_per_draw > s->caps.max_instances_per_draw)
		return s->ops->error("Unsupported VRX max_instances_per_draw %u (device maximum %u)", b->max_instances_per_draw, s->caps.max_instances_per_draw);
	if (s->ops->offscreen(s))
		return s->caps.offscreen || s->ops->error("Unsupported VRX offscreen target");
	return s->caps.presentation || s->ops->error("Unsupported VRX presentation");
}

bool vrx_backend_open(vrx_backend_t *b, vrx_backend_state_t *s, const vrx_frame_limits_t *limits, uint32_t limit)
{
	*b = (vrx_backend_t){.state = s, .max_instances_per_draw = limit ? limit : s->caps.max_instances_per_draw};
	vrx_pool_init(&s->compute.pool, s->ops->destroy_compute, s);
	s->compute.limits = s->caps.compute;
	s->device.compute = &s->compute;
	if (!supported(b))
		goto fail;
	if (!vrx_gring_allocator_init(&b->ring, limits)) {
		s->ops->error("Invalid or unavailable VRX frame budgets");
		goto fail;
	}
	b->resources = vrx_registry_create(s->buffers, &b->ring);
	if (!b->resources) {
		s->ops->error("VRX frame buffer creation failed");
		goto fail;
	}
	if (!s->ops->create_slots(b))
		goto fail;
	return true;
fail:
	vrx_backend_fini(b);
	return false;
}

static void end_recording(vrx_backend_t *b, const vrx_validated_frame_t *submitted, bool publish)
{
	vrx_registry_end(b->resources, submitted ? submitted->buffers : 0, submitted ? submitted->writes : NULL, submitted != NULL, publish);
	vrx_backend_state_t *s = b->state;
	vrx_pool_end(&s->compute.pool, s->slot, submitted ? submitted->compute : NULL);
	if (s->bindings) {
		vrx_pool_end(&s->bindings->pipelines, s->slot, submitted ? submitted->pipelines : NULL);
		vrx_pool_end(&s->bindings->materials, s->slot, submitted ? submitted->materials : NULL);
	}
}

static void retire(vrx_backend_t *b, uint32_t slot)
{
	vrx_backend_state_t *s = b->state;
	vrx_registry_complete(b->resources, slot);
	vrx_pool_complete(&s->compute.pool, slot);
	if (s->bindings) {
		vrx_pool_complete(&s->bindings->pipelines, slot);
		vrx_pool_complete(&s->bindings->materials, slot);
	}
}

static bool complete_slot(vrx_backend_t *b, uint32_t slot)
{
	vrx_backend_state_t *s = b->state;
	if (!s->pending[slot])
		return true;
	if (!s->ops->wait(s, slot))
		return false;
	s->pending[slot] = false;
	retire(b, slot);
	return true;
}

bool vrx_backend_begin(vrx_backend_t *b)
{
	vrx_backend_state_t *s = b->state;
	if (s->recovery != VRX_READY)
		return s->ops->error("Unconfirmed VRX submission, finalize before reuse");
	if (b->ring.mapped_base)
		return s->ops->error("VRX frame already active");
	if (!supported(b))
		return false;
	b->outcome        = VRX_FRAME_PENDING;
	s->frame_start_ns = s->device.clock_ns();
	b->cpu_frame_ns   = 0;
	if (!complete_slot(b, s->slot))
		return false;
	void *mapped = s->ops->map(s, s->slot);
	if (!mapped)
		return false;
	if (!vrx_gring_begin(&b->ring, s->slot, mapped)) {
		s->ops->unmap(s, s->slot);
		return s->ops->error("Invalid VRX ring state");
	}
	s->device.max_instances = b->max_instances_per_draw;
	vrx_registry_begin(b->resources, s->device);
	return true;
}

static void unmap(vrx_backend_t *b)
{
	b->state->ops->unmap(b->state, b->state->slot);
	b->ring.mapped_base = NULL;
}

bool vrx_backend_cancel(vrx_backend_t *b)
{
	if (!b->ring.mapped_base)
		return b->state->ops->error("No active VRX frame");
	unmap(b);
	end_recording(b, NULL, false);
	return true;
}

bool vrx_backend_fini(vrx_backend_t *b)
{
	if (!b || !b->state)
		return true;
	vrx_backend_state_t *s = b->state;
	if (b->ring.mapped_base)
		vrx_backend_cancel(b);
	if ((s->recovery != VRX_READY || s->presentation_pending) && !s->ops->idle(s))
		return false;
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
		if (!complete_slot(b, i))
			return false;
	if (s->recovery == VRX_WAIT_IDLE_FRAME)
		retire(b, s->slot);
	vrx_pool_fini(&s->compute.pool);
	if (s->bindings) {
		vrx_pool_fini(&s->bindings->materials);
		vrx_pool_fini(&s->bindings->pipelines);
	}
	if (b->resources)
		vrx_registry_destroy(b->resources);
	vrx_gring_allocator_fini(&b->ring);
	s->ops->close(s);
	*b = (vrx_backend_t){0};
	return true;
}

bool vrx_backend_submit(vrx_backend_t *b, const vrx_t2cmd_list_t *list)
{
	vrx_backend_state_t *s = b->state;
	if (!b->ring.mapped_base)
		return s->ops->error("No active VRX frame");
	b->outcome = VRX_FRAME_FAILED;
	vrx_validated_frame_t frame;
	const char           *error = vrx_validate_commands(b, list, &frame);
	if (error)
		return s->ops->error("%s", error);
	unmap(b);
	if (!list->head) {
		b->outcome = VRX_FRAME_EMPTY;
		end_recording(b, NULL, false);
		b->cpu_frame_ns = s->device.clock_ns() - s->frame_start_ns;
		return true;
	}
	vrx_submission_t result = s->ops->submit(b, &frame);
	bool             retain = result == VRX_SUBMITTED || result == VRX_PARTIAL || result == VRX_UNFENCED;
	end_recording(b, retain ? &frame : NULL, result == VRX_SUBMITTED);
	if (result == VRX_NOT_SUBMITTED)
		return false;
	if (result == VRX_UNFENCED || result == VRX_EMPTY_UNFENCED) {
		s->recovery = result == VRX_UNFENCED ? VRX_WAIT_IDLE_FRAME : VRX_WAIT_IDLE;
		return false;
	}
	s->pending[s->slot] = true;
	s->slot             = (s->slot + 1) % VRX_FRAMES_IN_FLIGHT;
	if (result == VRX_PARTIAL)
		return false;
	b->outcome = result == VRX_SKIPPED ? VRX_FRAME_SKIPPED : VRX_FRAME_SUBMITTED;
	if (result == VRX_SKIPPED && b->ring.uploads->graph)
		return s->ops->error("VRX graph skipped: no swapchain image, no uploads, exports or effects executed");
	b->cpu_frame_ns = s->device.clock_ns() - s->frame_start_ns;
	return true;
}
