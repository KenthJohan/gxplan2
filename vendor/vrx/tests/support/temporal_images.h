#pragma once
#include "temporal_scene.h"

/* Inject the backend's post-submit failure outcome after real native work.
 * The queue owns a fence, but the result must never become reusable. */
static const vrx_backend_ops_t *view_ops;
static vrx_submission_t         partial_view(const vrx_backend_t *b, const vrx_validated_frame_t *frame)
{
	assert(view_ops->submit(b, frame) == VRX_SUBMITTED);
	return VRX_PARTIAL;
}

static void failed_refresh(temporal_scene_t *scene, timeline_t *t, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download)
{
	vrx_renderer_t *r = scene->renderer;
	advance_layers(scene);
	demand_t             d     = {.frame = 20, .epoch = t->epoch, .count = 1, .requests = {{MAP_UPDATE, REQUIRED, 20, 20, 0}}};
	selection_t          s     = temporal_select(t, &d, PRIORITY);
	view_result_t        out   = record_views(scene, s, false, SIDE, 2, 1);
	vrx_backend_state_t *state = r->backend.state;
	unsigned             slot  = state->slot;
	view_ops                   = state->ops;
	vrx_backend_ops_t ops      = *view_ops;
	ops.submit                 = partial_view;
	state->ops                 = &ops;
	assert(!vrx_renderer_end(r) && state->pending[slot]);
	state->ops = view_ops;
	temporal_issue(t, s);
	assert(!vrx_transient_output(out.image[0]) && !vrx_transient_output(out.image[1]));
	assert(free_map(t) != s.buffer);
	check_bytes(r, device, download, (vrx_buffer_slice_t){out.marker, 0, 24}, out.points);
	assert(temporal_complete(t, 20, false) && t->latest == 19 && t->pending.source == 20);
}

/* Inspect actual copy destinations and draw order independently of the
 * selected plan. Entry uploads cannot count as scheduled map updates. */
static void check_view_commands(const vrx_t2cmd_list_t *list, selection_t s, vrx_buffer_handle_t map, vrx_buffer_handle_t marker)
{
	const unsigned groups[] = {MAIN_VIEW, s.effect ? OVERLAY : SECOND_VIEW, SECOND_VIEW};
	unsigned       stamps = 0, writes = 0, passes = 0, reads = 0;
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, list->buffer + pos, sizeof op);
		if (op == VRX_T2OP_COPY_BUFFER) {
			vrx_t2cmd_copy_buffer_t copy;
			memcpy(&copy, list->buffer + pos, sizeof copy);
			if (copy.destination.buffer.id == marker.id) {
				assert(copy.destination.byte_size == 24);
				stamps++;
			} else {
				assert(!passes && copy.destination.buffer.id == map.id && copy.destination.byte_size == MAP_BYTES);
				writes++;
			}
		} else if (op == VRX_T2OP_BEGIN_GRAPH_PASS || op == VRX_T2OP_NEXT_GRAPH_GROUP) {
			uint32_t id;
			memcpy(&id, list->buffer + pos + group_id_offset(op), sizeof id);
			assert(passes < 2u + s.effect && id == groups[passes]);
			passes++;
		} else if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t bind;
			memcpy(&bind, list->buffer + pos, sizeof bind);
			if (bind.slice.buffer.id == map.id) {
				assert(passes == (reads ? 2u + s.effect : 1u) && bind.slice.byte_size == MAP_BYTES);
				reads++;
			}
		}
		size_t bytes = vrx_t2_op_size(op);
		assert(bytes);
		pos += bytes;
	}
	assert(stamps == 1 && writes == s.refresh && reads == 2 && passes == 2u + s.effect);
}

/* Independent expected versions. Hold three submissions before the first
 * observation, then deliver proofs out of order. Delay the frame 9 writer
 * until a cut, and discard 13 after actual execution as a failed result. */
static void temporal_images(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, vrx_material_handle_t paint)
{
	const unsigned   source[]                       = {0, 1, 2, 3, 3, 3, 6, 6, 8, 9, 10, 10, 12, 13, 12, 15, 15, 17, 18, 19};
	temporal_scene_t scene                          = open_views(r, !device, paint);
	timeline_t       t                              = {0};
	vrx_output_t     previous[VRX_FRAMES_IN_FLIGHT] = {0};
	uint8_t          reference[2][BYTES], actual[3][2][BYTES];
	view_result_t    batch[3];
	for (unsigned frame = 1; frame < SDL_arraysize(source); frame++) {
		advance_layers(&scene);
		/* Epoch changes represent camera cut, resize and asset replacement.
		 * Frames 8 and 17 exercise a tighter second reader. */
		unsigned    epoch    = 1 + (frame >= 10) + (frame >= 12) + (frame >= 18);
		unsigned    side     = frame >= 12 ? 48 : SIDE;
		bool        fresh    = frame == 8 || frame == 17;
		bool        required = frame == 9 || frame == 13 || frame == 19;
		demand_t    d        = {.frame = frame, .epoch = epoch, .max_age = {4, fresh ? 0 : 2}, .limit = {2, 2}, .base = {1, 1}, .extra = {{1, 1}, {1, 1}}, .count = 2, .requests = {{CONTRIBUTION, SKIP, frame, frame, 2}, {MAP_UPDATE, required ? REQUIRED : DEFER, frame, frame + 4, 1}}};
		selection_t s        = temporal_select(&t, &d, PRIORITY);
		assert(s.source == source[frame] && s.refresh == (source[frame] == frame) && s.effect != s.refresh);
		if (frame == 9 || frame == 13) {
			view_result_t dropped = record_views(&scene, s, false, side, 2, 1);
			if (frame == 13) {
				assert(vrx_renderer_compile(r));
				reject_commands(r, r->commands.buffer, r->commands.head - 1);
			}
			assert(vrx_renderer_cancel(r) && !vrx_transient_output(dropped.image[0]));
			assert(t.latest == frame - 1);
		}
		view_result_t out  = record_views(&scene, s, false, side, 2, 1);
		unsigned      slot = r->backend.ring.frame_index;
		assert(!vrx_transient_output(previous[slot]));
		previous[slot] = out.image[0];
		assert(vrx_renderer_end(r));
		check_view_commands(&r->commands, s, scene.maps[s.buffer], out.marker);
		temporal_issue(&t, s);
		vrx_compile_stats_t stats = vrx_renderer_stats(r).compile;
		assert(stats.live_groups == 3u + s.refresh + s.effect && stats.emitted_draws == 6u + s.effect);
		/* First submit three writers. Then submit two frames reading
		 * version 3 followed by a replacement, without intervening waits. */
		unsigned index = frame <= 6 ? (frame - 1) % 3 : 0;
		batch[index]   = out;
		if (frame <= 6 && index < 2)
			continue;
		if (frame == 3)
			assert(t.flights[0].buffer != t.flights[1].buffer && t.flights[2].buffer != t.flights[0].buffer && t.flights[2].buffer != t.flights[1].buffer);
		if (frame == 6)
			assert(t.flights[0].buffer == t.buffer && t.flights[1].buffer == t.buffer && t.flights[2].buffer != t.buffer);
		for (unsigned j = 0; j <= index; j++) {
			read_views(device, download, batch[j], actual[j]);
			check_bytes(r, device, download, (vrx_buffer_slice_t){batch[j].marker, 0, 24}, batch[j].points);
		}
		if (frame == 3) {
			assert(temporal_complete(&t, 2, true) && temporal_complete(&t, 1, true) && t.latest == 2);
		}
		if (frame != 9 && frame != 6)
			assert(temporal_complete(&t, frame, frame != 13));
		if (frame == 10)
			assert(temporal_complete(&t, 9, true) && t.latest == 10);
		if (frame == 13)
			assert(t.latest == 12);
		for (unsigned j = 0; j <= index; j++) {
			unsigned      i        = frame - index + j;
			selection_t   expected = {.frame = i, .source = source[i], .epoch = epoch, .effect = source[i] != i};
			view_result_t ref      = record_views(&scene, expected, true, side, 2, 1);
			if (index == 2)
				assert(!vrx_transient_output(batch[j].image[0]));
			if (frame == 6) {
				/* Reference begin has waited for this exact slot. */
				assert(temporal_complete(&t, i, true));
				if (j < index)
					assert(t.latest == 3 && vrx_transient_output(batch[j + 1].image[0]));
			}
			assert(vrx_renderer_end(r));
			read_views(device, download, ref, reference);
			unsigned bytes = 4 * side * side;
			assert(memcmp(reference[0], reference[1], bytes));
			for (unsigned view = 0; view < 2; view++)
				assert(!memcmp(reference[view], actual[j][view], bytes));
		}
	}
	failed_refresh(&scene, &t, device, download);
	printf("temporal backend=%s mode=%u frames=19 views=38 markers=19 partial=1\n", device ? "sdl" : "vulkan", r->mode);
	close_views(&scene);
}
