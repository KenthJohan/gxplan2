#include "passes.h"
#include "lifetimes.h"
#include "copies.h"
#include "projection.h"
#include "../src/rendering/compiler/execution.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static vrx_logical_t *expand(const vrx_graph_definition_t *d, uint32_t choice, vrx_logical_desc_t *desc)
{
	vrx_root_set_t set = d->choices[choice];
	*desc              = (vrx_logical_desc_t){d->versions, d->version_count, d->passes, d->pass_count, d->work, d->work_count, d->edges, d->edge_count, set.roots, set.count};
	return vrx_logical_build(desc);
}

static void same_region(vrx_region_t a, vrx_region_t b)
{
	assert(a.kind == b.kind);
	if (a.kind == VRX_BUFFER_RANGE) {
		assert(!a.buffer.buffer.id && !b.buffer.buffer.id && a.buffer.byte_offset == b.buffer.byte_offset && a.buffer.byte_size == b.buffer.byte_size);
	} else {
		vrx_texture_view_t x = a.texture, y = b.texture;
		assert(!x.texture.id && !y.texture.id && x.first_mip == y.first_mip && x.mip_count == y.mip_count &&
		       x.first_layer == y.first_layer && x.layer_count == y.layer_count && x.aspects == y.aspects);
	}
}

/* Force independent expansion and both ordinary publications after plan
 * construction, including the compact cuts that do not appear in T2. */
static void compare(vrx_execution_plan_t *p, const vrx_graph_definition_t *d)
{
	for (uint32_t c = 0; c < d->choice_count; ++c) {
		vrx_plan_frame_t frame = vrx_plan_frame_acquire(p, c);
		assert(frame.plan == p && frame.choice == c && frame.revision);
		vrx_logical_desc_t desc;
		vrx_logical_t     *l = expand(d, c, &desc);
		assert(l);
		vrx_graph_t       *fresh  = vrx_graph_build(l);
		vrx_execution_t   *steps  = vrx_build_compact_schedule(l);
		const vrx_graph_t *actual = frame.schedule->graph;
		assert(fresh && steps && actual->live_count == fresh->live_count && steps->count == p->projections[c].execution->count);
		assert(actual->dependency_count == fresh->dependency_count && actual->lifetime_count == fresh->lifetime_count);
		for (uint32_t i = 0; i < fresh->live_count; ++i) {
			const vrx_work_group_t *a = actual->schedule[i], *b = fresh->schedule[i];
			assert(a->work->id == b->work->id && a->pass == b->pass && a->phase == b->phase && a->order == b->order);
			assert(a->access_count == b->access_count);
			for (size_t j = 0; j < a->access_count; ++j) {
				vrx_access_t x = a->accesses[j], y = b->accesses[j];
				assert(x.version == y.version && x.intent == y.intent && x.role == y.role && x.stage == y.stage);
				same_region(x.range, y.range);
			}
			assert(p->projections[c].execution->steps[i].group == steps->steps[i].group);
			assert(p->projections[c].execution->steps[i].order_after == steps->steps[i].order_after);
		}
		for (size_t i = 0; i < fresh->dependency_count; ++i) {
			vrx_dependency_t a = actual->dependencies[i], b = fresh->dependencies[i];
			assert(a.before == b.before && a.after == b.after && a.reasons == b.reasons);
		}
		for (size_t i = 0; i < fresh->lifetime_count; ++i) {
			vrx_lifetime_t a = actual->lifetimes[i], b = fresh->lifetimes[i];
			assert(a.version == b.version && a.first == b.first && a.last == b.last);
			same_region(a.range, b.range);
		}
		projection("plan", c, actual, p->projections[c].execution);
		free(steps);
		vrx_graph_free(fresh);
		vrx_logical_free(l);
		vrx_plan_frame_release(&frame);
		assert(!frame.plan && !frame.schedule && !frame.revision);
	}
}

static void rejected(const vrx_graph_definition_t *d, uint32_t choice, const char *reason)
{
	vrx_logical_desc_t desc;
	vrx_logical_t     *l = expand(d, choice, &desc);
	if (l) {
		assert(!vrx_graph_build(l));
		char diagnostic[512];
		snprintf(diagnostic, sizeof(diagnostic), "%s", vrx_logical_error());
		assert(!vrx_build_compact_schedule(l) && !strcmp(diagnostic, vrx_logical_error()));
		vrx_logical_free(l);
	}
	char expected[512];
	snprintf(expected, sizeof(expected), "%s", vrx_logical_error());
	if (!strstr(expected, reason))
		fprintf(stderr, "expected %s, got %s\n", reason, expected);
	assert(strstr(expected, reason));
	assert(!vrx_plan_compile(d));
	assert(!strcmp(expected, vrx_logical_error()));
	projection("plan", choice, NULL, NULL);
}

static vrx_version_t buffer(uint64_t id, uint32_t slot, uint32_t bytes)
{
	return (vrx_version_t){.id = id, .slot = slot, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = bytes}};
}

static vrx_version_t image(uint64_t id)
{
	return (vrx_version_t){.id = id, .slot = 99, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = {.mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR}}};
}

static vrx_access_t storage(uint64_t id, vrx_intent_t intent)
{
	return (vrx_access_t){.version = id, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = intent};
}

static vrx_execution_plan_t *scene(void)
{
	char          name[]      = "Overlay";
	vrx_version_t versions[]  = {image(7), buffer(5, 5, 240), image(6), buffer(4, 4, 32)};
	versions[3].origin        = VRX_IMPORTED_INITIALIZED;
	vrx_attachment_t colors[] = {
	{.view = versions[0].extent.texture, .load = VRX_LOAD, .input = 6, .output = 7},
	{.view = versions[2].extent.texture, .output = 6, .clear = {0, 0, 1, 1}}};
	vrx_render_group_t render[]  = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	vrx_access_t       arrows    = {.version = 5, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_VERTEX};
	vrx_access_t       compute[] = {storage(4, VRX_READ), storage(5, VRX_WRITE)};
	vrx_work_t         work[]    = {
    {.id = 1, .name = name, .render = render, .accesses = &arrows, .access_count = 1},
    {.id = 2, .render = render + 1},
    {.id = 3, .kind = VRX_WORK_COMPUTE, .accesses = compute, .access_count = 2}};
	vrx_work_id_t          groups[] = {2, 1};
	vrx_logical_phase_t    phase    = {501, VRX_PHASE_OPAQUE, groups, 2};
	vrx_logical_pass_t     pass     = {13, &phase, 1};
	vrx_plan_buffer_t      rules[]  = {{5, {0, 20, 4}, 42}, {4, {0, 8, 8}, 9}};
	vrx_root_t             roots[]  = {{VRX_ROOT_PRESENT, 6}, {VRX_ROOT_PRESENT, 7}};
	vrx_root_set_t         sets[]   = {{roots, 1}, {roots + 1, 1}, {0}, {roots, 1}};
	vrx_graph_definition_t d        = {.versions = versions, .version_count = COUNT(versions), .passes = &pass, .pass_count = 1, .work = work, .work_count = COUNT(work), .buffers = rules, .buffer_count = COUNT(rules), .choices = sets, .choice_count = COUNT(sets)};
	vrx_execution_plan_t  *p        = vrx_plan_compile(&d);
	assert(p);
	compare(p, &d);
	/* The repeated choice owns distinct results. Fail after A, B and
	 * empty have all staged, then read the original revision again. */
	assert(p->schedules[3].graph != p->schedules[0].graph);
	assert(p->projections[3].execution != p->projections[0].execution);
	sets[3] = (vrx_root_set_t){roots, 2};
	rejected(&d, 3, "ambiguous writes");
	sets[3]                = sets[0];
	vrx_plan_frame_t again = vrx_plan_frame_acquire(p, 3);
	assert(again.plan == p && again.schedule->graph->live_count == 1);
	assert(again.schedule->graph->schedule[0]->work->id == 2);
	check_use(again.schedule->graph, 6, 0, 0, VRX_ASPECT_COLOR, 1, 2);
	vrx_plan_frame_release(&again);
	/* Invalid second choice, then a completely dead invalid branch. */
	sets[1] = (vrx_root_set_t){roots, 2};
	rejected(&d, 1, "ambiguous writes");
	sets[1]          = (vrx_root_set_t){roots + 1, 1};
	roots[1].version = 123456;
	rejected(&d, 1, "undeclared root");
	roots[1].version = 7;
	d.choice_count   = 1;
	versions[3].slot = 99;
	rejected(&d, 0, "incompatible storage slot");
	versions[3].slot = 4;
	vrx_edge_t cycle = {1, 3};
	d.edges          = &cycle;
	d.edge_count     = 1;
	rejected(&d, 0, "cycle");
	d.edge_count     = 0;
	compute[1].range = (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer.byte_size = 100};
	rejected(&d, 0, "missing producer for read");
	compute[1].range = (vrx_region_t){0};
	colors[1].store  = VRX_STORE_DISCARD;
	rejected(&d, 0, "missing producer for read");
	colors[1].store  = VRX_STORE;
	work[2].dispatch = &(vrx_dispatch_t){.pipeline.id = 99};
	assert(!vrx_plan_compile(&d));
	work[2].dispatch = NULL;
	render[0].draws  = &(vrx_logical_draw_t){0};
	assert(!vrx_plan_compile(&d));
	render[0].draws                     = NULL;
	versions[3].extent.buffer.buffer.id = 12;
	assert(!vrx_plan_compile(&d));
	versions[3].extent.buffer.buffer.id = 0;
	versions[3].write.ring              = &(vrx_gring_allocator_t){0};
	assert(!vrx_plan_compile(&d));
	versions[3].write.ring = NULL;
	rules[0].layout.stride = 3;
	assert(!vrx_plan_compile(&d));
	rules[0].layout.stride = 20;
	colors[0].input        = 7;
	memset(name, 0, sizeof(name));
	memset(versions, 0, sizeof(versions));
	memset(work, 0, sizeof(work));
	memset(groups, 0, sizeof(groups));
	memset(roots, 0, sizeof(roots));
	return p;
}

static void revisions(void)
{
	vrx_execution_plan_t *p = scene();
	assert(!vrx_plan_frame_acquire(p, 4).plan);
	vrx_plan_frame_t a = vrx_plan_frame_acquire(p, 0), b = vrx_plan_frame_acquire(p, 1), empty = vrx_plan_frame_acquire(p, 2);
	assert(a.revision == b.revision && b.revision == empty.revision);
	assert(!empty.schedule->graph->live_count && !empty.schedule->graph->lifetime_count && !empty.schedule->pass_count);
	vrx_plan_frame_release(&empty);
	vrx_execution_plan_t *next = scene();
	vrx_plan_release(p);
	vrx_plan_frame_t other = vrx_plan_frame_acquire(next, 0);
	assert(a.revision != other.revision);
	vrx_plan_release(next);
	vrx_plan_frame_release(&other);
	const vrx_graph_definition_t *d = vrx_plan_definition(b.plan);
	assert(d->buffers[0].length_parameter == 42 && d->buffers[0].layout.stride == 20);
	assert(d->passes[0].phases[0].groups[1] == 1 && d->choices[1].roots[0].version == 7);
	assert(a.schedule->pass_count == 1 && a.schedule->graph->live_count == 1 && a.schedule->graph->schedule[0]->work->id == 2);
	check_use(a.schedule->graph, 6, 0, 0, VRX_ASPECT_COLOR, 1, 2);
	check_bytes(a.schedule->graph, 5, 0, 240, 0, 0);
	vrx_plan_frame_release(&a);
	const vrx_plan_schedule_t *s = b.schedule;
	const vrx_graph_t         *g = s->graph;
	assert(g->live_count == 3 && s->pass_count == 2 && g->dependency_count == 2);
	assert(s->passes[0].step == 1 && s->passes[0].color.clear[2] == 1);
	assert(s->passes[1].step == 3 && s->passes[1].color.load == VRX_LOAD && g->schedule[2]->order == VRX_PHASE_OPAQUE);
	assert(!strcmp(g->schedule[2]->work->name, "Overlay") && g->schedule[2]->work->render->attachments->input == 6);
	assert(g->dependencies[0].before == 2 && g->dependencies[0].reasons == (VRX_DEP_ORDER | VRX_DEP_RAW | VRX_DEP_WAW));
	assert(g->dependencies[1].before == 3 && g->dependencies[1].reasons == VRX_DEP_RAW);
	assert(s->sync[0].source == (1u << VRX_STAGE_ATTACHMENT) && s->sync[1].source == (1u << VRX_STAGE_COMPUTE));
	assert(s->sync[1].destination & (1u << VRX_STAGE_INPUT));
	check_bytes(g, 4, 0, 32, 0, 2);
	check_bytes(g, 5, 0, 240, 2, 3);
	check_use(g, 6, 0, 0, VRX_ASPECT_COLOR, 1, 3);
	check_use(g, 7, 0, 0, VRX_ASPECT_COLOR, 3, 4);
	vrx_plan_frame_release(&b);
}

static void imported(void)
{
	vrx_version_t v[]             = {image(61), image(62)};
	v[0].origin                   = VRX_IMPORTED_INITIALIZED;
	vrx_attachment_t       load   = {.view = v[0].extent.texture, .load = VRX_LOAD, .input = 61, .output = 62};
	vrx_render_group_t     render = {.attachments = &load, .attachment_count = 1};
	vrx_work_t             work   = {.id = 39, .name = "Bad load", .render = &render};
	vrx_logical_phase_t    phase  = {1, 0, &work.id, 1};
	vrx_logical_pass_t     pass   = {1, &phase, 1};
	vrx_root_set_t         choice = {&(vrx_root_t){VRX_ROOT_PRESENT, 62}, 0};
	vrx_graph_definition_t d      = {.versions = v, .version_count = 2, .passes = &pass, .pass_count = 1, .work = &work, .work_count = 1, .choices = &choice, .choice_count = 1};
	for (; choice.count <= 1; ++choice.count) {
		rejected(&d, 0, "imported color load");
		assert(strstr(vrx_logical_error(), "Bad load #39") && strstr(vrx_logical_error(), "version 61"));
	}
}

static void copies(void)
{
	vrx_version_t v[] = {buffer(1, 1, 16), buffer(2, 2, 16), buffer(3, 3, 16), buffer(4, 4, 16)};
	v[0].origin       = VRX_IMPORTED_INITIALIZED;
	vrx_access_t uses[6];
	vrx_work_t   work[3];
	for (unsigned i = 0; i < 3; ++i) {
		uses[2 * i]     = (vrx_access_t){.version = i + 2, .stage = VRX_STAGE_TRANSFER, .role = VRX_ACCESS_TRANSFER, .intent = VRX_WRITE};
		uses[2 * i + 1] = (vrx_access_t){.version = 1, .stage = VRX_STAGE_TRANSFER, .role = VRX_ACCESS_TRANSFER};
		work[i]         = copy_work(9 - i, uses + 2 * i);
	}
	work[2].observable               = true;
	vrx_root_t             roots[]   = {{VRX_ROOT_EXPORT, 2}, {VRX_ROOT_READBACK, 3}};
	vrx_root_set_t         choices[] = {{roots, 1}, {roots, 2}, {0}};
	vrx_edge_t             edges[]   = {{9, 8}, {8, 7}};
	vrx_plan_buffer_t      rules[]   = {{.version = 1, .length_parameter = 9}, {.version = 2, .length_parameter = 9},
	       {.version = 3, .length_parameter = 9}, {.version = 4, .length_parameter = 9}};
	vrx_graph_definition_t d         = {.versions = v, .version_count = COUNT(v), .work = work, .work_count = 3, .edges = edges, .edge_count = 2, .buffers = rules, .buffer_count = COUNT(rules), .choices = choices, .choice_count = COUNT(choices)};
	vrx_execution_plan_t  *p         = vrx_plan_compile(&d);
	assert(p);
	compare(p, &d);
	assert(p->projections[0].execution->steps[0].order_after && p->projections[0].execution->count == 2);
	assert(p->schedules[0].graph->dependencies[0].after == 7 && !p->schedules[0].sync[0].source);
	assert(p->schedules[1].graph->live_count == 3 && p->schedules[1].graph->dependency_count == 2);
	assert(p->schedules[2].graph->live_count == 1 && p->schedules[2].graph->schedule[0]->work->id == 7);
	vrx_plan_release(p);

	/* B writes the input of A. With A culled, B -> A -> C still
	 * requires a copy cut after B. With A live, its read retains B. */
	uses[3].version = 2;
	choices[1]      = (vrx_root_set_t){roots + 1, 1};
	p               = vrx_plan_compile(&d);
	assert(p);
	compare(p, &d);
	const vrx_graph_t *dead = p->schedules[0].graph, *live = p->schedules[1].graph;
	assert(dead->live_count == 2 && dead->dependency_count == 1);
	assert(dead->schedule[0]->work->id == 9 && dead->schedule[1]->work->id == 7);
	assert(dead->dependencies[0].before == 9 && dead->dependencies[0].after == 7 &&
	       dead->dependencies[0].reasons == VRX_DEP_ORDER);
	assert(p->projections[0].execution->steps[0].order_after && !p->projections[0].execution->steps[1].order_after);
	assert(live->live_count == 3 && live->dependency_count == 2);
	assert(live->dependencies[1].before == 9 && live->dependencies[1].after == 8 &&
	       live->dependencies[1].reasons == (VRX_DEP_ORDER | VRX_DEP_RAW));
	assert(p->projections[1].execution->steps[0].order_after && p->projections[1].execution->steps[1].order_after);
	assert(p->schedules[2].graph->live_count == 1 && !p->projections[2].execution->steps[0].order_after);
	vrx_plan_release(p);

	/* A, B, C in declaration order. The later B -> A data arc must
	 * still win over C -> A in the unresolved predecessor walk. */
	vrx_work_t cycle[]         = {work[1], work[0], work[2]};
	cycle[0].name              = "A";
	cycle[1].name              = "B";
	cycle[2].name              = "C";
	vrx_graph_definition_t bad = d;
	bad.work                   = cycle;
	bad.edges                  = (vrx_edge_t[]){{9, 8}, {7, 8}, {8, 9}, {8, 7}};
	bad.edge_count             = 4;
	rejected(&bad, 0, "dependency cycle [A #8] [B #9]");
	uses[3].version           = 1;
	choices[1]                = (vrx_root_set_t){roots, 2};
	rules[2].length_parameter = 10;
	assert(!vrx_plan_compile(&d) && strstr(vrx_logical_error(), "different copy lengths"));
	rules[2].length_parameter = 9;
	v[1].slot                 = 1;
	rejected(&d, 0, "invalid buffer copy");
}

/* Two disjoint patches and a copy of the intermediate value. Only a
 * single middle word changes again before the final export. */
static void partial(void)
{
	vrx_version_t v[]   = {buffer(1, 41, 16), buffer(2, 42, 16), buffer(3, 42, 16), buffer(4, 42, 16), buffer(5, 43, 16)};
	v[0].origin         = VRX_IMPORTED_INITIALIZED;
	v[2].previous       = 2;
	v[3].previous       = 3;
	vrx_access_t uses[] = {
	transfer(1, VRX_READ, 0, 16), transfer(2, VRX_WRITE, 0, 16),
	transfer(1, VRX_READ, 4, 4), transfer(3, VRX_WRITE, 12, 4),
	transfer(3, VRX_WRITE, 0, 4), transfer(1, VRX_READ, 8, 4),
	transfer(1, VRX_READ, 12, 4), transfer(4, VRX_WRITE, 4, 4),
	transfer(3, VRX_READ, 0, 16), transfer(5, VRX_WRITE, 0, 16)};
	vrx_work_t work[]                = {copy_work(1, uses + 6), copy_work(8, uses + 2), copy_work(7, uses + 4), copy_work(9, uses), copy_work(10, uses + 8)};
	work[4].observable               = true;
	vrx_root_t             roots[]   = {{VRX_ROOT_EXPORT, 4}, {VRX_ROOT_EXPORT, 3}};
	vrx_root_set_t         choices[] = {{roots, 1}, {roots + 1, 1}, {0}};
	vrx_graph_definition_t d         = {.versions = v, .version_count = COUNT(v), .work = work, .work_count = COUNT(work), .choices = choices, .choice_count = COUNT(choices)};
	vrx_execution_plan_t  *p         = vrx_plan_compile(&d);
	assert(p);
	compare(p, &d);
	const vrx_graph_t *g = p->schedules[0].graph;
	assert(g->live_count == 5 && g->schedule[3]->work->id == 10 && g->schedule[4]->work->id == 1);
	check_bytes(g, 2, 0, 4, 1, 1);
	check_bytes(g, 2, 4, 4, 1, 4);
	check_bytes(g, 2, 8, 4, 1, 6);
	check_bytes(g, 2, 12, 4, 1, 1);
	check_bytes(g, 3, 0, 4, 2, 6);
	check_bytes(g, 3, 4, 8, 0, 0);
	check_bytes(g, 3, 12, 4, 3, 6);
	check_bytes(g, 4, 4, 4, 5, 6);
	check_bytes(g, 5, 0, 16, 4, 4);
	check_bytes(p->schedules[1].graph, 2, 4, 8, 1, 5);
	check_bytes(p->schedules[2].graph, 2, 4, 8, 1, 4);
	vrx_plan_release(p);
	choices[0].count = 2;
	rejected(&d, 0, "ambiguous writes to shared storage");
}

static void interleaved(void)
{
	enum { FIRST = 100000,
		SECOND   = 3,
		RESUME   = 7,
		DEAD     = 10 };
	vrx_version_t v[] = {buffer(1, 1, 60), buffer(2, 2, 6), buffer(3, 3, 256), image(4), image(5), image(6), image(7), buffer(8, 8, 60)};
	for (unsigned i = 0; i < COUNT(v); ++i)
		if (v[i].extent.kind == VRX_BUFFER_RANGE)
			v[i].origin = VRX_IMPORTED_INITIALIZED;
	vrx_plan_buffer_t  buffers[] = {{1, {0, 20, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {1, 64, 64}, 0}, {8, {0, 20, 4}, 0}};
	vrx_work_id_t      ids[]     = {FIRST, SECOND, RESUME, DEAD};
	vrx_attachment_t   color[4];
	vrx_render_group_t render[4];
	vrx_work_t         work[4];
	vrx_access_t       uses[4][3];
	const uint32_t     offset[] = {0, 64, 192, 0}, size[] = {128, 128, 64, 64};
	for (unsigned i = 0; i < COUNT(work); ++i) {
		bool load  = i == 1 || i == 2;
		color[i]   = (vrx_attachment_t){.view = v[3].extent.texture, .load = load ? VRX_LOAD : VRX_CLEAR, .input = load ? 3 + i : 0, .output = 4 + i};
		render[i]  = (vrx_render_group_t){.attachments = color + i, .attachment_count = 1};
		uses[i][0] = (vrx_access_t){.version = i == 3 ? 8 : 1, .role = VRX_ACCESS_VERTEX};
		uses[i][1] = (vrx_access_t){.version = 2, .role = VRX_ACCESS_INDEX};
		uses[i][2] = (vrx_access_t){.version = 3, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .range = {.kind = VRX_BUFFER_RANGE, .buffer = {.byte_offset = offset[i], .byte_size = size[i]}}};
		work[i]    = (vrx_work_t){.id = ids[i], .render = render + i, .accesses = uses[i], .access_count = 3};
	}
	vrx_logical_phase_t    phases[] = {{501, VRX_PHASE_BACK_TO_FRONT, ids + 1, 1}, {UINT32_MAX, VRX_PHASE_STRICT, (vrx_work_id_t[]){FIRST, DEAD, RESUME}, 3}};
	vrx_logical_pass_t     passes[] = {{62, phases, 1}, {90000, phases + 1, 1}};
	vrx_root_set_t         choice   = {&(vrx_root_t){VRX_ROOT_PRESENT, 6}, 1};
	vrx_graph_definition_t d        = {
	       .versions      = v,
	       .version_count = COUNT(v),
	       .work          = work,
	       .work_count    = COUNT(work),
	       .passes        = passes,
	       .pass_count    = 2,
	       .choices       = &choice,
	       .choice_count  = 1,
	       .buffers       = buffers,
	       .buffer_count  = COUNT(buffers),
    };
	vrx_execution_plan_t *p = vrx_plan_compile(&d);
	assert(p);
	compare(p, &d);
	check_views(p->schedules[0].graph);
	assert(p->schedules->pass_count == (MERGE_PASSES ? 1u : 3u));
	assert(p->schedules->passes[0].group_count == (MERGE_PASSES ? 3u : 1u));
	assert(p->schedules->passes[0].step == 1 && p->schedules->passes[0].color.load == VRX_CLEAR);
	for (uint32_t i = 0; i < 3; ++i)
		assert(p->schedules[0].graph->schedule[i]->work->id == ids[i]);
	vrx_plan_release(p);

	/* An observable middle group cuts both sides, even with no packets.
	 * The load after it must still see the stored version. */
	work[1].observable = true;
	p                  = vrx_plan_compile(&d);
	assert(p && p->schedules->pass_count == 3);
	for (uint32_t i = 0; i < 3; ++i)
		assert(p->schedules->passes[i].step == i + 1 && p->schedules->passes[i].group_count == 1);
	vrx_plan_release(p);
	work[1].observable = false;
	/* Conflicting target slots, feedback and unsupported store actions
	 * cannot become executable by grouping. */
	v[4].slot++;
	assert(!vrx_plan_compile(&d));
	v[4].slot--;
	uses[1][0] = (vrx_access_t){.version = 4, .role = VRX_ACCESS_SAMPLED, .stage = VRX_STAGE_FRAGMENT};
	assert(!vrx_plan_compile(&d));
	uses[1][0]     = uses[0][0];
	color[1].store = VRX_STORE_DISCARD + 1;
	assert(!vrx_plan_compile(&d));
	color[1].store = VRX_STORE_DISCARD;
	assert(!vrx_plan_compile(&d));
}

static void texture_reads(void)
{
	vrx_version_t v[]       = {image(1), image(2), image(3)};
	v[2].slot               = 100;
	v[2].origin             = VRX_IMPORTED_INITIALIZED;
	vrx_texture_view_t both = {.first_mip = 3, .mip_count = 4, .first_layer = 10, .layer_count = 6, .aspects = VRX_ASPECT_DEPTH | VRX_ASPECT_STENCIL};
	v[2].extent.texture     = both;
	vrx_access_t reads[]    = {
    {.version = 3, .role = VRX_ACCESS_SAMPLED, .stage = VRX_STAGE_FRAGMENT},
    {.version = 3, .role = VRX_ACCESS_SAMPLED, .stage = VRX_STAGE_FRAGMENT, .range = {.kind = VRX_TEXTURE_RANGE, .texture = {.first_mip = 4, .mip_count = 2, .first_layer = 12, .layer_count = 2, .aspects = VRX_ASPECT_STENCIL}}},
    };
	vrx_attachment_t   colors[] = {{.view = v[0].extent.texture, .output = 1}, {.view = v[1].extent.texture, .output = 2, .store = VRX_STORE_DISCARD}};
	vrx_render_group_t render[] = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	vrx_work_t         work[]   = {
    {.id = 4, .render = render, .observable = true, .accesses = reads, .access_count = 1},
    {.id = 3, .render = render + 1, .observable = true, .accesses = reads + 1, .access_count = 1}};
	vrx_work_id_t          ids[]  = {4, 3};
	vrx_logical_phase_t    phase  = {1, 0, ids, 2};
	vrx_logical_pass_t     pass   = {1, &phase, 1};
	vrx_root_set_t         choice = {0};
	vrx_graph_definition_t d      = {
	     .versions      = v,
	     .version_count = COUNT(v),
	     .passes        = &pass,
	     .pass_count    = 1,
	     .work          = work,
	     .work_count    = COUNT(work),
	     .choices       = &choice,
	     .choice_count  = 1,
    };
	vrx_execution_plan_t *p = vrx_plan_compile(&d);
	assert(p);
	compare(p, &d);
	const vrx_graph_t *g = p->schedules[0].graph;
	for (unsigned mip = 3; mip < 7; ++mip)
		for (unsigned layer = 10; layer < 16; ++layer) {
			check_use(g, 3, mip, layer, VRX_ASPECT_DEPTH, 0, 1);
			bool shared = mip >= 4 && mip < 6 && layer >= 12 && layer < 14;
			check_use(g, 3, mip, layer, VRX_ASPECT_STENCIL, 0, shared ? 2 : 1);
		}
	assert(g->schedule[1]->accesses[1].intent == VRX_MAY_WRITE);
	check_use(g, 2, 0, 0, VRX_ASPECT_COLOR, 2, 2);
	vrx_plan_release(p);
	choice = (vrx_root_set_t){&(vrx_root_t){VRX_ROOT_PRESENT, 2}, 1};
	rejected(&d, 0, "missing producer for root");
}

int main(void)
{
	revisions();
	imported();
	copies();
	partial();
	interleaved();
	texture_reads();
}
