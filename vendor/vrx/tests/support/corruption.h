#pragma once
#include "../../src/rendering/backend/internal.h"

/* A rejected list must never reach the native queue, even temporarily. */
static vrx_submission_t unexpected_submit(const vrx_backend_t *backend, const vrx_validated_frame_t *frame)
{
	(void)backend;
	(void)frame;
	abort();
}

static void reject_commands(vrx_renderer_t *r, const uint8_t *bytes, size_t size)
{
	vrx_backend_state_t     *state  = r->backend.state;
	const vrx_backend_ops_t *native = state->ops;
	vrx_backend_ops_t        ops    = *native;
	ops.submit                      = unexpected_submit;
	state->ops                      = &ops;
	vrx_t2cmd_list_t saved          = r->commands;
	r->commands.buffer              = bytes;
	r->commands.head = r->commands.capacity = size;
	uint8_t *mapping                        = r->backend.ring.mapped_base;
	unsigned slot                           = state->slot;
	assert(mapping && !vrx_renderer_submit(r) && r->backend.outcome == VRX_FRAME_FAILED);
	assert(r->backend.ring.mapped_base == mapping && state->slot == slot && !state->pending[slot]);
	r->commands = saved;
	state->ops  = native;
}

/* Preserve the entire intervening stream, including work IDs and
 * physical pass transitions. The two bodies need not have equal size. */
static void reject_swapped(vrx_renderer_t *r, const size_t start[2], const size_t end[2])
{
	const vrx_t2cmd_list_t *list    = &r->commands;
	const uint8_t          *bytes   = list->buffer;
	uint8_t                *swapped = malloc(list->head);
	assert(swapped && start[0] < end[0] && end[0] <= start[1] && start[1] < end[1] && end[1] <= list->head);
	size_t first = end[0] - start[0], second = end[1] - start[1];
	memcpy(swapped, bytes, start[0]);
	memcpy(swapped + start[0], bytes + start[1], second);
	memcpy(swapped + start[0] + second, bytes + end[0], start[1] - end[0]);
	memcpy(swapped + end[1] - first, bytes + start[0], first);
	memcpy(swapped + end[1], bytes + end[1], list->head - end[1]);
	reject_commands(r, swapped, list->head);
	free(swapped);
}
