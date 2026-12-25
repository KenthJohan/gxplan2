#pragma once
#include "plan_inputs.h"

/* Stable declaration bounds for the matrix scenes. One vertex read per
 * distinct producer, regardless of the number of consuming packets. */
enum { MODELS = 1,
	INDICES,
	VERTICES,
	COLORS = VERTICES + PRODUCERS,
	INPUTS = COLORS + VIEWS };

static bool observable(scene_t s, unsigned i)
{
	return s.chain ? s.effects && i == 1 : i < s.live;
}

static vrx_execution_plan_t *scene_definition(scene_t s)
{
	vrx_version_t       versions[2 * PRODUCERS + VIEWS + 3];
	vrx_plan_buffer_t   buffers[PRODUCERS + 2];
	vrx_work_t          work[PRODUCERS + VIEWS];
	vrx_access_t        uses[3 * PRODUCERS + 3 * VIEWS];
	vrx_edge_t          edges[VIEWS];
	vrx_attachment_t    colors[VIEWS];
	vrx_render_group_t  renders[VIEWS];
	vrx_logical_phase_t phases[VIEWS];
	vrx_logical_pass_t  passes[VIEWS];
	unsigned            n = 0, b = 0, a = 0;
	if (s.indexed) {
		versions[n++] = plan_buffer(MODELS, MODELS, 64 * s.draws, VRX_IMPORTED_INITIALIZED);
		versions[n++] = plan_buffer(INDICES, INDICES, 6, VRX_IMPORTED_INITIALIZED);
		buffers[b++]  = (vrx_plan_buffer_t){MODELS, {1, 64, 64}, 0};
		buffers[b++]  = (vrx_plan_buffer_t){INDICES, {0, VRX_INDEX_U16, 2}, 0};
	}
	for (unsigned i = 0; i < (s.writers ? s.writers : 1); ++i) {
		versions[n]                             = plan_buffer(VERTICES + i, VERTICES, 24, s.writers ? VRX_PRODUCED : VRX_IMPORTED_INITIALIZED);
		versions[n++].extent.buffer.byte_offset = 24 * i;
		buffers[b++]                            = (vrx_plan_buffer_t){VERTICES + i, {0, 8, 4}, 0};
	}
	for (unsigned i = 0; i < s.views; ++i) {
		versions[n++]  = plan_image(COLORS + i, COLORS, VRX_PRODUCED);
		colors[i]      = plan_color(s.chain && i ? COLORS + i - 1 : 0, COLORS + i);
		renders[i]     = (vrx_render_group_t){.attachment_count = 1, .attachments = colors + i};
		unsigned first = a;
		if (s.writers == PRODUCERS) {
			for (unsigned k = 0; k < PRODUCERS; ++k)
				uses[a++] = plan_read(VERTICES + k, VRX_ACCESS_VERTEX);
		} else
			uses[a++] = plan_read(VERTICES + (s.writers > 1 ? i : 0), VRX_ACCESS_VERTEX);
		if (s.indexed) {
			uses[a++] = plan_read(INDICES, VRX_ACCESS_INDEX);
			uses[a++] = plan_read(MODELS, VRX_ACCESS_STORAGE);
		}
		work[i]   = (vrx_work_t){.id = i + 1, .render = renders + i, .observable = observable(s, i), .accesses = uses + first, .access_count = a - first};
		phases[i] = (vrx_logical_phase_t){i + 1, s.order, &work[i].id, 1};
		passes[i] = (vrx_logical_pass_t){i + 1, phases + i, 1};
		edges[i]  = (vrx_edge_t){i + 1, i + 2};
	}
	for (unsigned i = 0; i < s.writers; ++i) {
		versions[n++]     = plan_buffer(INPUTS + i, INPUTS + i, 32, VRX_IMPORTED_INITIALIZED);
		work[s.views + i] = (vrx_work_t){.id = s.views + 1 + i, .kind = VRX_WORK_COMPUTE, .accesses = uses + a, .access_count = 2};
		uses[a++]         = plan_device(INPUTS + i, false, VRX_READ);
		uses[a++]         = plan_device(VERTICES + i, false, VRX_WRITE);
	}
	const vrx_root_t      output = {VRX_ROOT_EXPORT, COLORS + s.views - 1};
	const vrx_root_set_t  choice = {s.chain ? &output : NULL, s.chain};
	vrx_execution_plan_t *plan   = vrx_plan_compile(&(vrx_graph_definition_t){
	  .versions = versions, .version_count = n, .buffers = buffers, .buffer_count = b, .passes = passes, .pass_count = s.views, .edges = edges, .edge_count = s.views - 1, .work = work, .work_count = s.views + s.writers, .choices = &choice, .choice_count = 1});
	if (!plan) {
		fprintf(stderr, "%s: %s\n", s.name, vrx_logical_error());
		abort();
	}
	return plan;
}
