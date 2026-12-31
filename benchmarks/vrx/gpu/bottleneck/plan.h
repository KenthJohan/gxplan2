#pragma once
#include "plan_inputs.h"

/* A producer can have several real consumers. Keep the indirect guard,
 * candidate and records together when selecting a frustum. */
static vrx_execution_plan_t *make_plan(const Scene *s)
{
	vrx_version_t v[8 + 6 * CAMERAS + VIEWS] = {
	plan_buffer(VERTICES, VERTICES, VIEWS * 48, VRX_IMPORTED_INITIALIZED),
	plan_buffer(INDICES, INDICES, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(ALBEDO, ALBEDO, CELLS * 16, VRX_IMPORTED_INITIALIZED),
	plan_buffer(HEIGHTS, HEIGHTS, CELLS * 4, VRX_IMPORTED_INITIALIZED)};
	vrx_plan_buffer_t rules[]                       = {{VERTICES, {0, 16, 4}, 0}, {INDICES, {0, 2, 2}, 0},
	                      {ALBEDO, material_layout, 0}, {TABLE, layout, 0}};
	vrx_access_t      shadows[]                     = {plan_device(HEIGHTS, false, VRX_READ), plan_device(SHADOW, false, VRX_WRITE)};
	vrx_access_t      lighting[]                    = {plan_device(HEIGHTS, false, VRX_READ), plan_device(SHADOW, false, VRX_READ),
	                        plan_device(ALBEDO, false, VRX_READ), plan_device(LIGHT, false, VRX_WRITE)};
	vrx_access_t      blur[]                        = {plan_device(LIGHT, false, VRX_READ), plan_device(FILTER, false, VRX_WRITE)};
	vrx_access_t      expand[]                      = {plan_device(s->post ? FILTER : LIGHT, false, VRX_READ), plan_device(TABLE, false, VRX_WRITE)};
	vrx_work_t        work[4 + 3 * CAMERAS + VIEWS] = {
    {.id = DEPTH, .kind = VRX_WORK_COMPUTE, .accesses = shadows, .access_count = 2},
    {.id = SHADE, .kind = VRX_WORK_COMPUTE, .accesses = lighting, .access_count = 4},
    {.id = EXPAND, .kind = VRX_WORK_COMPUTE, .accesses = expand, .access_count = 2},
    {.id = BLUR, .kind = VRX_WORK_COMPUTE, .accesses = blur, .access_count = 2}};
	unsigned nv = 4, nw = 3 + s->post;
	for (unsigned b = SHADOW; b <= TABLE; b++)
		if (b != FILTER || s->post)
			v[nv++] = plan_buffer(b, b, sizes[b], VRX_PRODUCED);

	vrx_access_t inputs[CAMERAS][3], scans[CAMERAS][2], masks[CAMERAS], reads[CAMERAS][5];
	vrx_prefix_t prefix[CAMERAS];
	vrx_root_t   roots[CAMERAS + VIEWS];
	for (unsigned p = 0; p < s->producers; p++) {
		unsigned camera = version(CAMERA, p), mask = version(MASK, p), args = version(COMMAND, p);
		unsigned flag = version(FLAG, p), records = version(RECORDS, p);
		v[nv++] = plan_buffer(camera, camera, sizeof(Frustum), VRX_IMPORTED_INITIALIZED);
		for (unsigned b = MASK; b <= RECORDS; b++) {
			unsigned id = version(b, p);
			v[nv++]     = plan_buffer(id, id, sizes[b], VRX_PRODUCED);
		}
		inputs[p][0] = plan_device(TABLE, false, VRX_READ);
		inputs[p][1] = plan_device(camera, false, VRX_READ);
		inputs[p][2] = plan_device(mask, false, VRX_WRITE);
		if (s->hierarchical) {
			// Only the block totals change. The header and ranks are inherited.
			unsigned next     = version(SCANNED, p);
			v[nv]             = plan_buffer(next, mask, sizes[MASK], VRX_PRODUCED);
			v[nv++].previous  = mask;
			scans[p][0]       = plan_device(next, false, VRX_WRITE);
			scans[p][1]       = plan_device(mask, false, VRX_READ);
			scans[p][0].range = scans[p][1].range = plan_range(8, BLOCKS * 4);
			work[nw++]                            = (vrx_work_t){.id = SCAN + p, .kind = VRX_WORK_COMPUTE, .accesses = scans[p], .access_count = 2};
		}
		masks[p]    = plan_device(s->hierarchical ? version(SCANNED, p) : mask, false, VRX_READ);
		prefix[p]   = (vrx_prefix_t){.records = records, .count = args, .overflow = flag, .capacity = COUNT, .stride = 16, .index_count = 3, .instances = TABLE};
		work[nw++]  = (vrx_work_t){.id = CLASSIFY + p, .kind = VRX_WORK_COMPUTE, .accesses = inputs[p], .access_count = 3};
		work[nw++]  = (vrx_work_t){.id = SCATTER + p, .kind = VRX_WORK_COMPUTE, .accesses = masks + p, .access_count = 1, .prefix = prefix + p};
		roots[p]    = (vrx_root_t){VRX_ROOT_READBACK, flag};
		reads[p][0] = plan_read(VERTICES, VRX_ACCESS_VERTEX);
		reads[p][1] = plan_read(INDICES, VRX_ACCESS_INDEX);
		reads[p][2] = plan_read(TABLE, VRX_ACCESS_STORAGE);
		reads[p][3] = (vrx_access_t){.version = args, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT};
		reads[p][4] = (vrx_access_t){.version = records, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ_PREFIX, .count = args};
	}
	vrx_transient_t    output[VIEWS];
	vrx_attachment_t   color[VIEWS];
	vrx_render_group_t render[VIEWS];
	vrx_work_id_t      draws[VIEWS];
	for (unsigned i = 0; i < s->views; i++) {
		unsigned id             = TARGET + i;
		v[nv++]                 = plan_image(id, id, VRX_PRODUCED);
		output[i]               = (vrx_transient_t){.slot = id, .width = extent(s->width, i), .height = extent(s->height, i)};
		roots[s->producers + i] = (vrx_root_t){VRX_ROOT_EXPORT, id};
		color[i]                = plan_color(0, id);
		render[i]               = (vrx_render_group_t){.attachments = color + i, .attachment_count = 1};
		draws[i]                = DRAW + i;
		work[nw++]              = (vrx_work_t){.id = draws[i], .accesses = reads[i / s->readers], .access_count = 5, .render = render + i};
	}
	/* Each view starts a new sequence domain. Readers share the
	 * producer's logical ID as well as its physical record range. */
	vrx_logical_phase_t phases[VIEWS];
	for (unsigned i = 0; i < s->views; i++)
		phases[i] = (vrx_logical_phase_t){i + 1, VRX_PHASE_STRICT, draws + i, 1};
	vrx_logical_pass_t    pass = {1, phases, s->views};
	vrx_root_set_t        set  = {roots, s->producers + s->views};
	vrx_execution_plan_t *plan = vrx_plan_compile(&(vrx_graph_definition_t){
	.versions = v, .version_count = nv, .buffers = rules, .buffer_count = 4, .work = work, .work_count = nw, .passes = &pass, .pass_count = 1, .transients = output, .transient_count = s->views, .choices = &set, .choice_count = 1});
	if (!plan) {
		fprintf(stderr, "%s\n", vrx_logical_error());
		abort();
	}
	vrx_plan_frame_t   f = vrx_plan_acquire(plan, 0);
	const vrx_graph_t *g = f.schedule->graph;
	assert(g->live_count == nw && f.schedule->pass_count == s->views);
	unsigned seen = 0, classified = 0, scanned = 0;
	for (size_t j = 0; j < g->dependency_count; j++) {
		vrx_dependency_t d = g->dependencies[j];
		if (!(d.reasons & VRX_DEP_RAW))
			continue;
		for (unsigned p = 0; p < s->producers; p++) {
			if (d.before == CLASSIFY + p && d.after == (s->hierarchical ? SCAN : SCATTER) + p)
				classified |= 1u << p;
			if (d.before == SCAN + p && d.after == SCATTER + p)
				scanned |= 1u << p;
		}
		if (d.before >= SCATTER && d.before < SCATTER + s->producers) {
			assert(d.after >= DRAW && d.after < DRAW + s->views && (d.after - DRAW) / s->readers == d.before - SCATTER);
			seen |= 1u << (d.after - DRAW);
		}
	}
	assert(seen == (1u << s->views) - 1);
	assert(classified == (1u << s->producers) - 1 && scanned == (s->hierarchical ? classified : 0));
	vrx_plan_frame_release(&f);
	return plan;
}
