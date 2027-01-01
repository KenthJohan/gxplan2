#include "blocks.h"
#include "image_plans.h"
#include "../../src/rendering/compiler/execution.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum Scene { FLECS,
	EFFECT,
	BRIDGE,
	DEAD_READ };

/* Model examples/flecs_render_graph/src/graph.c at setup. Preserve work
 * IDs, separate passes, both roots, shared body reads and arrow capacity.
 * Variants isolate the effect rule and paths across a culled load. */
static vrx_execution_plan_t *scene(enum Scene variant)
{
	const vrx_version_t v[] = {
	plan_buffer(1, 1, 60, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(3, 3, 512 * 16, VRX_IMPORTED_INITIALIZED), plan_buffer(4, 4, 513 * 8, VRX_IMPORTED_INITIALIZED),
	plan_buffer(5, 5, 512 * 9 * 20, VRX_PRODUCED), plan_image(6, 6, VRX_PRODUCED), plan_image(7, 6, VRX_PRODUCED), plan_image(8, 6, VRX_PRODUCED)};
	const vrx_plan_buffer_t  arrays[]   = {{1, {0, 20, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {2, 16, 16}, 3}, {4, {0, 8, 8}, 4}, {5, {0, 20, 4}, 5}};
	const vrx_access_t       geometry[] = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(2, VRX_ACCESS_INDEX), plan_read(3, VRX_ACCESS_STORAGE)};
	const vrx_access_t       generate[] = {plan_device(3, false, VRX_READ), plan_device(4, false, VRX_READ), plan_device(5, false, VRX_WRITE)};
	const vrx_access_t       arrows     = plan_read(5, VRX_ACCESS_VERTEX);
	const vrx_attachment_t   color[]    = {plan_color(0, 6), plan_color(6, 7), plan_color(6, 8)};
	const vrx_render_group_t render[]   = {{.attachments = color, .attachment_count = 1}, {.attachments = color + 1, .attachment_count = 1}, {.attachments = color + 2, .attachment_count = 1}};
	const vrx_work_t         work[]     = {
    {.id = 2, .render = render, .accesses = geometry, .access_count = 3, .observable = variant == EFFECT},
    {.id = 3, .kind = VRX_WORK_COMPUTE, .accesses = generate, .access_count = 3},
    {.id = 1, .render = render + 1, .accesses = &arrows, .access_count = 1},
    {.id = 4, .render = render + 2}};
	const vrx_logical_phase_t phases[] = {{2, VRX_PHASE_STRICT, &work[0].id, 1}, {1, VRX_PHASE_STRICT, &work[2].id, 1}, {4, VRX_PHASE_STRICT, &work[3].id, 1}};
	const vrx_logical_pass_t  passes[] = {{2, phases, 1}, {1, phases + 1, 1}, {4, phases + 2, 1}};
	const vrx_root_t          roots[]  = {{VRX_ROOT_PRESENT, 6}, {VRX_ROOT_PRESENT, 7}};
	const vrx_root_set_t      sets[]   = {{roots, 1}, {roots + 1, 1}};
	const vrx_edge_t          path[]   = {{4, 3}, {2, 4}};
	unsigned                  dead     = variant == BRIDGE || variant == DEAD_READ;
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 7 + dead, .buffers = arrays, .buffer_count = 5, .work = work, .work_count = 3 + dead, .passes = passes, .pass_count = 2 + dead, .edges = path, .edge_count = dead + (variant == BRIDGE), .choices = sets, .choice_count = 2});
}

typedef struct {
	const vrx_work_group_t *vertex[BLOCK_LIMIT]; /* Ranked by work ID, independent of schedule. */
	Partition               p;
} Live;

static unsigned rank_of(const Live *l, unsigned id)
{
	for (unsigned i = 0; i < l->p.graph.vertices; ++i)
		if (l->vertex[i]->work->id == id)
			return i;
	abort();
}

static Live project(const vrx_graph_t *g)
{
	Live       l = {0};
	Partition *p = &l.p;
	assert(g->live_count <= BLOCK_LIMIT && g->dependency_count <= EDGE_LIMIT);
	p->graph.vertices = g->live_count;
	for (unsigned i = 0; i < g->live_count; ++i) {
		const vrx_work_group_t *v = g->schedule[i];
		unsigned                j = i;
		while (j && l.vertex[j - 1]->work->id > v->work->id) {
			l.vertex[j] = l.vertex[j - 1];
			--j;
		}
		l.vertex[j] = v;
	}
	/* Ask to group all live renders. Each device operation stays alone. */
	unsigned renders = BLOCK_LIMIT;
	for (unsigned i = 0; i < g->live_count; ++i) {
		if (l.vertex[i]->work->kind == VRX_WORK_RENDER) {
			if (renders == BLOCK_LIMIT)
				renders = p->blocks++;
			p->member[i] = renders;
		} else
			p->member[i] = p->blocks++;
	}
	for (size_t i = 0; i < g->dependency_count; ++i) {
		vrx_dependency_t d               = g->dependencies[i];
		p->graph.edges[p->graph.count++] = (BlockEdge){rank_of(&l, d.before), rank_of(&l, d.after)};
	}
	return l;
}

/* Probe the existing pass planner on a private step list. There is one
 * target and at most one copy. Keep each work ID and its copy cut. */
static unsigned passes(const vrx_execution_plan_t *plan, unsigned choice, const Live *l, const unsigned order[])
{
	const vrx_graph_t *g     = plan->schedules[choice].graph;
	vrx_execution_t   *steps = malloc(sizeof(*steps) + g->live_count * sizeof(*steps->steps));
	assert(steps);
	steps->count = g->live_count;
	for (unsigned i = 0; i < g->live_count; ++i) {
		const vrx_work_group_t *v   = l->vertex[order[i]];
		bool                    cut = false;
		if (v->work->kind == VRX_WORK_COPY)
			for (size_t j = 0; j < g->dependency_count; ++j)
				cut |= g->dependencies[j].before == v->work->id && (g->dependencies[j].reasons & VRX_DEP_ORDER);
		steps->steps[i] = (vrx_step_t){v - plan->logical->groups, cut};
		printf(" %u", v->work->id);
	}
	vrx_version_id_t stored = 0;
	unsigned         count  = 0;
	for (unsigned i = 0; i < steps->count; ++i) {
		if (!l->vertex[order[i]]->work->render)
			continue;
		vrx_plan_pass_t pass;
		assert(vrx_physical_pass(plan->logical, steps, i, &stored, &pass));
		assert(pass.step == i + 1 && pass.group_count && pass.group_count <= steps->count - i);
		i += pass.group_count - 1;
		++count;
	}
	free(steps);
	printf(" (passes=%u)", count);
	return count;
}

/* These scene inputs have one complete source per version. Derive new
 * inclusive bounds directly from the uses, including the terminal read. */
static void scene_bounds(const Live *l, const unsigned order[], vrx_root_set_t roots, const vrx_graph_t *published)
{
	unsigned first[8] = {0}, last[8] = {0};
	for (unsigned i = 0; i < l->p.graph.vertices; ++i) {
		const vrx_work_group_t *v = l->vertex[order[i]];
		for (size_t j = 0; j < v->access_count; ++j) {
			const vrx_access_t *a = v->accesses + j;
			assert(a->version < 8);
			if (a->intent == VRX_WRITE)
				first[a->version] = i + 1;
			last[a->version] = i + 1;
		}
	}
	assert(roots.count == 1 && roots.roots[0].version < 8);
	last[roots.roots[0].version] = l->p.graph.vertices + 1;
	if (published) {
		bool seen[8] = {0};
		for (size_t i = 0; i < published->lifetime_count; ++i) {
			vrx_lifetime_t use = published->lifetimes[i];
			assert(use.version < 8 && !seen[use.version]);
			assert(first[use.version] == use.first && last[use.version] == use.last);
			seen[use.version] = true;
		}
		for (unsigned i = 1; i <= 7; ++i)
			assert(seen[i] == !!last[i]);
	}
	printf(" versions");
	for (unsigned i = 1; i <= 7; ++i)
		if (last[i])
			printf(" %u[%u,%u]", i, first[i], last[i]);
	if (last[5])
		assert(first[5] == (published ? 2u : 1u) && last[5] == 3);
}

/* Deliberately omit one indispensable arc. Demand a false witness
 * that actually reverses this pair. */
static void omit(const Live *l, unsigned before, unsigned after)
{
	Partition   broken = l->p;
	BlockGraph *g      = &broken.graph;
	unsigned    a = rank_of(l, before), b = rank_of(l, after);
	g->count = 0;
	for (unsigned i = 0; i < l->p.graph.count; ++i) {
		BlockEdge e = l->p.graph.edges[i];
		if (e.from != a || e.to != b)
			g->edges[g->count++] = e;
	}
	assert(g->count + 1 == l->p.graph.count);
	BlockCheck r = check_blocks(&broken);
	assert(r.contiguous);
	unsigned pos[BLOCK_LIMIT];
	for (unsigned i = 0; i < g->vertices; ++i)
		pos[r.witness[i]] = i;
	assert(pos[b] < pos[a]);
	printf("  false positive without %u->%u\n", before, after);
}

typedef struct {
	const char *name;
	unsigned    current[BLOCK_LIMIT], orders, contiguous, passes, joined;
	bool        inspect_scene;
} Case;

/* Check reasons separately even for a pair already implied by a path.
 * Scopes are conservative per group. These are not native barriers. */
static void expect(const vrx_plan_schedule_t *s, unsigned from, unsigned to, unsigned reasons, unsigned source, unsigned destination)
{
	for (size_t i = 0; i < s->graph->dependency_count; ++i) {
		vrx_dependency_t d = s->graph->dependencies[i];
		if (d.before == from && d.after == to) {
			assert(d.reasons == reasons && s->sync[i].source == source && s->sync[i].destination == destination);
			return;
		}
	}
	abort();
}

enum {
	INPUT    = 1u << VRX_STAGE_INPUT,
	VERTEX   = 1u << VRX_STAGE_VERTEX,
	SAMPLE   = 1u << VRX_STAGE_FRAGMENT,
	COLOR    = 1u << VRX_STAGE_ATTACHMENT,
	COMPUTE  = 1u << VRX_STAGE_COMPUTE,
	TRANSFER = 1u << VRX_STAGE_TRANSFER,
	LOAD     = VRX_DEP_RAW | VRX_DEP_WAW
};

static void inspect(vrx_execution_plan_t *plan, unsigned choice, Case test)
{
	assert(plan);
	vrx_plan_frame_t frame = vrx_plan_frame_acquire(plan, choice);
	assert(frame.plan == plan);
	const vrx_plan_schedule_t *s = frame.schedule;
	const vrx_graph_t         *g = s->graph;
	Live                       l = project(g);
	BlockCheck                 r = check_blocks(&l.p);
	printf("%s orders=%u contiguous=%u\n  current", test.name, r.orders, r.contiguous);
	assert(r.orders == test.orders && r.contiguous == test.contiguous);
	for (unsigned i = 0; i < BLOCK_LIMIT; ++i) {
		assert((i < g->live_count) == !!test.current[i]);
		if (i < g->live_count) {
			assert(g->schedule[i]->work->id == test.current[i]);
			assert(l.vertex[r.first[i]] == g->schedule[i]);
		}
	}
	assert(s->pass_count == test.passes && passes(plan, choice, &l, r.first) == test.passes);
	if (test.inspect_scene)
		scene_bounds(&l, r.first, plan->definition.choices[choice], g);
	if (r.contiguous) {
		printf("\n  witness");
		assert(passes(plan, choice, &l, r.witness) == test.joined);
		if (test.inspect_scene && g->live_count > 1)
			scene_bounds(&l, r.witness, plan->definition.choices[choice], NULL);
	}
	printf("\n  edges");
	for (size_t i = 0; i < g->dependency_count; ++i) {
		vrx_dependency_t d    = g->dependencies[i];
		vrx_plan_sync_t  sync = s->sync[i];
		printf(" %u->%u/%u/%x+%x", d.before, d.after, d.reasons, sync.source, sync.destination);
		assert((d.reasons == VRX_DEP_ORDER) ? (!sync.source && !sync.destination) : (sync.source && sync.destination));
	}
	putchar('\n');
	if (!r.contiguous) {
		if (test.inspect_scene)
			omit(&l, 2, 3);
		else {
			omit(&l, 8, 1);
			omit(&l, 1, 12);
		}
	}
	vrx_plan_frame_release(&frame);
}

int main(void)
{
	for (enum Scene v = FLECS; v <= DEAD_READ; ++v) {
		vrx_execution_plan_t *p       = scene(v);
		const char           *names[] = {"overlay", "observable clear", "explicit bridge", "data to dead reader"};
		if (v == FLECS)
			inspect(p, 0, (Case){"scene", {2}, 1, 1, 1, 1, true});
		inspect(p, 1, (Case){names[v], {2, 3, 1}, v == BRIDGE ? 1 : 2, v != BRIDGE, 2, v == EFFECT ? 2 : 1, true});
		const vrx_plan_schedule_t *s = p->schedules + 1;
		assert(s->graph->dependency_count == 2u + (v == BRIDGE));
		expect(s, 2, 1, LOAD, COLOR, INPUT | COLOR);
		expect(s, 3, 1, VRX_DEP_RAW, COMPUTE, INPUT | COLOR);
		if (v == BRIDGE)
			expect(s, 2, 3, VRX_DEP_ORDER, 0, 0);
		vrx_plan_release(p);
	}
	vrx_execution_plan_t *chain = image_plan();
	inspect(chain, 0, (Case){"adjacent", {32, 20, 4}, 1, 1, 1, 1, false});
	inspect(chain, 1, (Case){"red clear", {17}, 1, 1, 1, 1, false});
	inspect(chain, 2, (Case){"empty", {0}, 1, 1, 0, 0, false});
	assert(chain->schedules[0].graph->dependency_count == 3);
	expect(chain->schedules, 32, 4, VRX_DEP_ORDER | VRX_DEP_WAW, COLOR, COLOR);
	expect(chain->schedules, 32, 20, LOAD, COLOR, INPUT | VERTEX | SAMPLE | COLOR);
	expect(chain->schedules, 20, 4, LOAD | VRX_DEP_WAR, INPUT | VERTEX | SAMPLE | COLOR, INPUT | SAMPLE | COLOR);
	vrx_plan_release(chain);
	for (unsigned copy = 0; copy < 2; ++copy) {
		vrx_execution_plan_t *p = array_overwrite_plan(copy);
		inspect(p, 0, (Case){copy ? "vertex copy" : "vertex dispatch", {8, 1, 12}, 1, 0, 2, 0, false});
		unsigned device = copy ? TRANSFER : COMPUTE;
		assert(p->schedules[0].graph->dependency_count == 3);
		expect(p->schedules, 8, 1, VRX_DEP_WAR, INPUT | SAMPLE, device);
		expect(p->schedules, 1, 12, VRX_DEP_RAW, device, INPUT | SAMPLE | COLOR);
		expect(p->schedules, 8, 12, LOAD | VRX_DEP_ORDER, COLOR, INPUT | SAMPLE | COLOR);
		vrx_plan_release(p);
		p = overwrite_plan(copy);
		inspect(p, 0, (Case){copy ? "matrix copy" : "matrix dispatch", {11, 9, 4, 8, 1, 12}, 1, 0, 2, 0, false});
		assert(p->schedules[0].graph->dependency_count == 7);
		expect(p->schedules, 11, 9, VRX_DEP_WAW, COMPUTE, COMPUTE);
		expect(p->schedules, 9, 4, VRX_DEP_RAW, COMPUTE, COMPUTE);
		expect(p->schedules, 4, 8, VRX_DEP_RAW, COMPUTE, INPUT | VERTEX | SAMPLE);
		expect(p->schedules, 4, 1, VRX_DEP_WAW, COMPUTE, device);
		expect(p->schedules, 8, 1, VRX_DEP_WAR, INPUT | VERTEX | SAMPLE, device);
		expect(p->schedules, 1, 12, VRX_DEP_ORDER, 0, 0);
		expect(p->schedules, 8, 12, LOAD | VRX_DEP_ORDER, COLOR, INPUT | SAMPLE | COLOR);
		vrx_plan_release(p);
	}
}
