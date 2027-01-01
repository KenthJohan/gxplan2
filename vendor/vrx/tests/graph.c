/* Expected schedules and dependency pairs are independent of
 * declaration and access array positions. */
#include "variable_work.h"
#include "copies.h"
#include "lifetimes.h"
#include "projection.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Both projections must agree even on diagnostics and copy intervals. */
static vrx_graph_t *checked_graph(const vrx_logical_t *logical)
{
	vrx_graph_t *g = vrx_graph_build(logical);
	char         expected[512];
	snprintf(expected, sizeof(expected), "%s", vrx_logical_error());
	vrx_execution_t *live = vrx_build_compact_schedule(logical);
	assert(!!g == !!live && !strcmp(vrx_logical_error(), expected));
	if (!g) {
		projection("graph", 0, NULL, NULL);
		return NULL;
	}
	assert(live->count == g->live_count);
	for (uint32_t i = 0; i < live->count; ++i) {
		const vrx_step_t       *step  = live->steps + i;
		const vrx_work_group_t *group = g->schedule[i];
		assert(logical->groups + step->group == group);
		bool cut = false;
		if (group->work->kind == VRX_WORK_COPY)
			for (size_t j = 0; j < g->dependency_count; ++j)
				if (g->dependencies[j].before == group->work->id && (g->dependencies[j].reasons & VRX_DEP_ORDER))
					cut = true;
		assert(cut == step->order_after);
	}
	projection("graph", 0, g, live);
	free(live);
	return g;
}

static vrx_region_t bytes(uint64_t backing, uint32_t first, uint32_t count)
{
	return (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = {{backing}, first, count}};
}

static vrx_access_t storage(vrx_version_id_t id, vrx_intent_t intent, vrx_region_t range)
{
	return (vrx_access_t){.version = id, .role = VRX_ACCESS_STORAGE, .stage = VRX_STAGE_COMPUTE, .intent = intent, .range = range};
}

static void verify(const vrx_logical_desc_t *d, const vrx_work_id_t *order, size_t count,
const vrx_dependency_t *deps, size_t pairs)
{
	vrx_logical_t *l = vrx_logical_build(d);
	vrx_graph_t   *g = l ? checked_graph(l) : NULL;
	if (!g)
		fprintf(stderr, "%s\n", vrx_logical_error());
	assert(g && g->live_count == count && g->dependency_count == pairs);
	for (size_t i = 0; i < count; ++i)
		assert(g->schedule[i]->work->id == order[i]);
	for (size_t i = 0; i < pairs; ++i) {
		vrx_dependency_t edge = g->dependencies[i];
		assert(edge.before == deps[i].before && edge.after == deps[i].after && edge.reasons == deps[i].reasons);
	}
	vrx_graph_free(g);
	vrx_logical_free(l);
}

static void reject(const vrx_logical_desc_t *d, const char *reason, const char *a, const char *b)
{
	vrx_logical_t *l = vrx_logical_build(d);
	assert(l && !checked_graph(l));
	vrx_logical_free(l);
	const char *error = vrx_logical_error();
	assert(strstr(error, reason) && strstr(error, a) && strstr(error, b));
}

static void variable(void)
{
	vrx_version_t      v[4];
	vrx_logical_desc_t d      = visibility_desc(v, (vrx_buffer_slice_t){{999}, 64, 64});
	vrx_work_t         work[] = {visibility_work[0], visibility_work[1]};
	d.work                    = work;
	/* Both the count and the guarded read depend on one producer. */
	verify(&d, (vrx_work_id_t[]){CULL, DRAW_VISIBLE}, 2, &(vrx_dependency_t){CULL, DRAW_VISIBLE, VRX_DEP_RAW}, 1);
	work[0].observable = false;
	verify(&d, (vrx_work_id_t[]){CULL}, 1, NULL, 0);
	d.roots      = (vrx_root_t[]){overflow_readback, {VRX_ROOT_EXPORT, VISIBLE}};
	d.root_count = 2;
	reject(&d, "missing producer for root", "version 41", "Cull");

	/* A camera upload named after both consumers moves first. */
	d.root_count         = 1;
	work[0].observable   = true;
	v[3].origin          = VRX_PRODUCED;
	vrx_version_t all[]  = {v[0], v[1], v[2], v[3], {.id = 103, .origin = VRX_IMPORTED_INITIALIZED, .extent = bytes(4, 0, 64)}};
	vrx_access_t  copy[] = {
    {.version = 103, .role = VRX_ACCESS_TRANSFER, .stage = VRX_STAGE_TRANSFER},
    {.version = CAMERA, .role = VRX_ACCESS_TRANSFER, .stage = VRX_STAGE_TRANSFER, .intent = VRX_WRITE}};
	d.versions              = all;
	d.version_count         = COUNT(all);
	d.work                  = (vrx_work_t[]){work[0], work[1], {.id = 200, .name = "Upload", .kind = VRX_WORK_COPY, .accesses = copy, .access_count = 2}};
	d.work_count            = 3;
	vrx_dependency_t deps[] = {{CULL, DRAW_VISIBLE, VRX_DEP_RAW}, {200, CULL, VRX_DEP_RAW}};
	verify(&d, (vrx_work_id_t[]){200, CULL, DRAW_VISIBLE}, 3, deps, COUNT(deps));
	d.edges      = &(vrx_edge_t){DRAW_VISIBLE, CULL};
	d.edge_count = 1;
	reject(&d, "cycle", "Cull", "Draw visible");
	d.edge_count           = 0;
	vrx_work_t duplicate[] = {work[0], work[1], work[1]};
	duplicate[2].id        = 101;
	duplicate[2].name      = "Duplicate";
	d.work                 = duplicate;
	assert(!vrx_logical_build(&d) && strstr(vrx_logical_error(), "ambiguous writes") &&
	       strstr(vrx_logical_error(), "Cull") && strstr(vrx_logical_error(), "Duplicate"));
}

static void shuffle(void *data, size_t count, size_t size, uint32_t *state)
{
	unsigned char *items = data;
	while (count > 1) {
		*state   = *state * 1664525u + 1013904223u;
		size_t j = *state % count;
		--count;
		for (size_t k = 0; k < size; ++k) {
			unsigned char tmp       = items[count * size + k];
			items[count * size + k] = items[j * size + k];
			items[j * size + k]     = tmp;
		}
	}
}

#define SHUFFLE(items) shuffle(items, COUNT(items), sizeof(*(items)), &seed)

/* Generated argument reads must delay reuse only where the argument
 * bytes intersect the overwrite. Native indirect commands belong to M9. */
static void indirect(void)
{
	vrx_version_t v[]    = {{.id = 1, .extent = bytes(73, 0, 64)}, {.id = 2, .extent = bytes(73, 16, 8)}};
	vrx_access_t  uses[] = {
    storage(1, VRX_WRITE, bytes(0, 0, 32)), storage(1, VRX_WRITE, bytes(0, 32, 32)),
    {.version = 1, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT, .range = bytes(0, 12, 24)},
    {.version = 1, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT, .range = bytes(0, 40, 16)},
    storage(2, VRX_WRITE, bytes(0, 16, 8))};
	vrx_render_group_t render = {0};
	vrx_work_t         work[] = {
    {.id = 4, .kind = VRX_WORK_RENDER, .render = &render, .observable = true, .accesses = uses + 2, .access_count = 1},
    {.id = 8, .kind = VRX_WORK_COMPUTE, .accesses = uses, .access_count = 1},
    {.id = 1, .kind = VRX_WORK_COMPUTE, .accesses = uses + 4, .access_count = 1},
    {.id = 7, .kind = VRX_WORK_COMPUTE, .accesses = uses + 1, .access_count = 1},
    {.id = 9, .kind = VRX_WORK_RENDER, .render = &render, .observable = true, .accesses = uses + 3, .access_count = 1}};
	vrx_logical_phase_t phases[] = {{1, 0, (vrx_work_id_t[]){4}, 1}, {2, 0, (vrx_work_id_t[]){9}, 1}};
	vrx_logical_pass_t  passes[] = {{1, phases, 1}, {2, phases + 1, 1}};
	vrx_logical_desc_t  desc     = {.versions = v, .version_count = 2, .work = work, .work_count = COUNT(work), .passes = passes, .pass_count = 2, .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 2}, .root_count = 1};
	vrx_dependency_t    deps[]   = {{4, 1, VRX_DEP_WAR}, {7, 4, VRX_DEP_RAW}, {7, 9, VRX_DEP_RAW}, {8, 1, VRX_DEP_WAW}, {8, 4, VRX_DEP_RAW}};
	uint32_t            seed     = 29;
	for (unsigned i = 0; i < 128; ++i) {
		SHUFFLE(work);
		SHUFFLE(v);
		SHUFFLE(passes);
		verify(&desc, (vrx_work_id_t[]){7, 8, 4, 1, 9}, 5, deps, COUNT(deps));
	}
}

static void branches(void)
{
	vrx_version_id_t   shared     = (UINT64_C(1) << 40) + 3;
	vrx_texture_view_t color      = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_version_t      versions[] = {
    {.id = shared, .extent = bytes(90, 0, 64)}, {.id = 3, .extent = bytes(90, 16, 16)},
    {.id = 5, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}}, {.id = 6, .extent = bytes(0, 0, 4)},
    {.id = 7, .extent = bytes(0, 0, 4)}, {.id = 8, .extent = bytes(90, 0, 64)}};
	vrx_access_t writes[] = {
	storage(shared, VRX_WRITE, bytes(0, 0, 32)), storage(shared, VRX_WRITE, bytes(0, 32, 16)),
	storage(shared, VRX_WRITE, bytes(0, 48, 16)), storage(3, VRX_WRITE, (vrx_region_t){0}),
	storage(6, VRX_WRITE, (vrx_region_t){0}), storage(8, VRX_WRITE, (vrx_region_t){0})};
	vrx_access_t       read   = storage(shared, VRX_READ, bytes(0, 0, 12));
	vrx_access_t       unused = storage(shared, VRX_READ, bytes(0, 48, 16));
	vrx_access_t       effect = {.version = 7, .intent = VRX_MAY_WRITE, .stage = VRX_STAGE_FRAGMENT, .role = VRX_ACCESS_STORAGE};
	vrx_logical_draw_t draw   = {.vertices = shared, .geometry = {.vertices = {{90}, 4, 16}, .vertex_stride = 4, .count = 4}, .flags = VRX_SIDE_EFFECT};
	vrx_access_t       view[] = {
    {.version = shared, .role = VRX_ACCESS_STORAGE, .stage = VRX_STAGE_VERTEX, .range = bytes(0, 16, 24)},
    {.version = shared, .role = VRX_ACCESS_STORAGE, .stage = VRX_STAGE_FRAGMENT, .range = bytes(0, 24, 8)}};
	vrx_attachment_t clear  = {.view = color, .load = VRX_CLEAR, .output = 5};
	vrx_work_t       work[] = {
    {.id = 20, .name = "Present", .kind = VRX_WORK_RENDER, .render = &(vrx_render_group_t){&clear, 1, NULL, 0}, .accesses = view, .access_count = 2},
    {.id = 40, .name = "Effect", .kind = VRX_WORK_RENDER, .render = &(vrx_render_group_t){NULL, 0, &draw, 1}, .accesses = &effect, .access_count = 1},
    {.id = 90, .name = "Disjoint", .kind = VRX_WORK_COMPUTE, .accesses = &read, .access_count = 1, .observable = true},
    {.id = 80, .kind = VRX_WORK_COMPUTE, .accesses = writes, .access_count = 1},
    {.id = 60, .kind = VRX_WORK_COMPUTE, .accesses = writes + 1, .access_count = 1},
    {.id = 11, .name = "Dead tail", .kind = VRX_WORK_COMPUTE, .accesses = writes + 2, .access_count = 1},
    {.id = 2, .name = "Reuse", .kind = VRX_WORK_COMPUTE, .accesses = writes + 3, .access_count = 1},
    {.id = 10, .name = "Readback", .kind = VRX_WORK_COMPUTE, .accesses = writes + 4, .access_count = 1},
    {.id = 1, .name = "Dead alias", .kind = VRX_WORK_COMPUTE, .accesses = writes + 5, .access_count = 1},
    {.id = 4, .name = "Dead reader", .kind = VRX_WORK_COMPUTE, .accesses = &unused, .access_count = 1}};
	vrx_logical_phase_t phases[] = {{57, VRX_PHASE_STRICT, (vrx_work_id_t[]){20}, 1}, {6, VRX_PHASE_OPAQUE, (vrx_work_id_t[]){40}, 1}};
	vrx_logical_pass_t  passes[] = {{17, phases, 1}, {3, phases + 1, 1}};
	vrx_root_t          roots[]  = {{VRX_ROOT_PRESENT, 5}, {VRX_ROOT_EXPORT, 3}, {VRX_ROOT_READBACK, 6}};
	vrx_edge_t          edges[]  = {{60, 20}, {11, 40}, {60, 20}};
	vrx_logical_desc_t  d        = {versions, COUNT(versions), passes, COUNT(passes), work, COUNT(work), edges, COUNT(edges), roots, COUNT(roots)};
	/* Two independent views must finish before reuse, the disjoint reader
	 * can run later. Neither a dead alias nor its ordering pins dead work. */
	vrx_work_id_t    expected[] = {10, 60, 80, 20, 40, 2, 90};
	vrx_dependency_t deps[]     = {
    {20, 2, VRX_DEP_WAR}, {40, 2, VRX_DEP_WAR}, {60, 20, VRX_DEP_ORDER | VRX_DEP_RAW},
    {80, 2, VRX_DEP_WAW}, {80, 20, VRX_DEP_RAW}, {80, 40, VRX_DEP_RAW}, {80, 90, VRX_DEP_RAW}};
	uint32_t seed = 12;
	for (unsigned i = 0; i < 128; ++i) {
		SHUFFLE(work);
		SHUFFLE(versions);
		SHUFFLE(passes);
		SHUFFLE(roots);
		SHUFFLE(edges);
		SHUFFLE(view);
		verify(&d, expected, COUNT(expected), deps, COUNT(deps));
	}
	clear.store = VRX_STORE_DISCARD;
	reject(&d, "missing producer for root", "Present", "version 5");
}

static void coverage(void)
{
	vrx_version_t v      = {.id = 100, .extent = bytes(0, 5, 16)};
	vrx_access_t  uses[] = {storage(100, VRX_READ, bytes(0, 7, 9)), storage(100, VRX_WRITE, bytes(0, 5, 8)),
	 storage(100, VRX_WRITE, bytes(0, 13, 7))};
	vrx_work_t    work[] = {
    {.id = 5, .name = "Reader", .kind = VRX_WORK_COMPUTE, .accesses = uses, .access_count = 1, .observable = true},
    {.id = 9, .name = "Left", .kind = VRX_WORK_COMPUTE, .accesses = uses + 1, .access_count = 1},
    {.id = 1, .name = "Right", .kind = VRX_WORK_COMPUTE, .accesses = uses + 2, .access_count = 1}};
	vrx_logical_desc_t d      = {.versions = &v, .version_count = 1, .work = work, .work_count = 3};
	vrx_dependency_t   deps[] = {{1, 5, VRX_DEP_RAW}, {9, 5, VRX_DEP_RAW}};
	verify(&d, (vrx_work_id_t[]){1, 9, 5}, 3, deps, 2);
	d.roots      = &(vrx_root_t){VRX_ROOT_EXPORT, 100};
	d.root_count = 1;
	reject(&d, "missing producer for root", "version 100", "Right");
	d.root_count  = 0;
	uses[2].range = bytes(0, 14, 7);
	reject(&d, "missing producer", "Reader", "100");
	uses[2].range = bytes(0, 12, 8);
	reject(&d, "ambiguous writes", "Left", "Right");
	uses[2].range  = bytes(0, 13, 8);
	uses[2].intent = VRX_MAY_WRITE;
	reject(&d, "missing producer", "Reader", "100");
	work[0].observable = false;
	d.work_count       = 1;
	reject(&d, "missing producer", "Reader", "100");
	uses[0].version = 123456;
	assert(!vrx_logical_build(&d) && strstr(vrx_logical_error(), "undeclared") &&
	       strstr(vrx_logical_error(), "Reader") && strstr(vrx_logical_error(), "123456"));
	uses[0].version = 100;
	uses[0].range   = bytes(0, 5, 17);
	assert(!vrx_logical_build(&d) && strstr(vrx_logical_error(), "Reader"));
}

/* A sparse middle version writes the two outside words. The draw-equivalent
 * read and a terminal use must still select the middle two words of the seed.
 * A later writer may replace only one of those two words. */
static void partial_updates(void)
{
	vrx_region_t  extent = bytes(42, 0, 16);
	vrx_version_t v[]    = {
    {.id = 4, .extent = extent, .previous = 3},
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = bytes(41, 0, 16)},
    {.id = 2, .extent = extent},
    {.id = 3, .extent = extent, .previous = 2}};
	vrx_access_t uses[] = {
	transfer(1, VRX_READ, 0, 16), transfer(2, VRX_WRITE, 0, 16),
	transfer(1, VRX_READ, 4, 4), transfer(3, VRX_WRITE, 12, 4),
	transfer(3, VRX_WRITE, 0, 4), transfer(1, VRX_READ, 8, 4),
	transfer(1, VRX_READ, 12, 4), transfer(4, VRX_WRITE, 4, 4),
	storage(3, VRX_READ, extent)};
	vrx_work_t         work[] = {copy_work(1, uses + 6), copy_work(8, uses + 2), copy_work(7, uses + 4), copy_work(9, uses),
	        {.id = 10, .kind = VRX_WORK_COMPUTE, .accesses = uses + 8, .access_count = 1, .observable = true}};
	vrx_logical_desc_t d      = {.versions = v, .version_count = COUNT(v), .work = work, .work_count = COUNT(work), .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 4}, .root_count = 1};
	vrx_dependency_t   deps[] = {{7, 10, VRX_DEP_RAW}, {8, 10, VRX_DEP_RAW}, {9, 1, VRX_DEP_WAW},
	  {9, 7, VRX_DEP_WAW}, {9, 8, VRX_DEP_WAW}, {9, 10, VRX_DEP_RAW}, {10, 1, VRX_DEP_WAR}};
	verify(&d, (vrx_work_id_t[]){9, 7, 8, 10, 1}, 5, deps, COUNT(deps));
	uses[8].range = bytes(42, 8, 4); /* Disjoint inherited read need not wait for either patch. */
	verify(&d, (vrx_work_id_t[]){9, 1, 7, 8, 10}, 5, deps + 2, 4);
	work[4].observable = false;
	verify(&d, (vrx_work_id_t[]){9, 1, 7, 8}, 4, deps + 2, 3);
	uses[7].range = bytes(42, 4, 8);
	uses[6].range = bytes(41, 0, 8);
	verify(&d, (vrx_work_id_t[]){1, 7, 8}, 3, NULL, 0); /* Entire seed superseded. */
	v[3].previous = 0;
	reject(&d, "missing producer", "version 3", "#10");
	v[3].previous = 4;
	reject(&d, "cycle", "version 3", "version 4");
	v[3].previous = 1;
	assert(!vrx_logical_build(&d)); /* Different backing. */
	v[3].previous = 2;
	uses[6].range = bytes(41, 0, 4);
	assert(!vrx_logical_build(&d)); /* Unequal copy lengths. */
	uses[6] = transfer(2, VRX_READ, 0, 8);
	assert(!vrx_logical_build(&d)); /* Self-overlap. */
	uses[6]        = transfer(1, VRX_READ, 0, 8);
	uses[7].intent = VRX_MAY_WRITE;
	assert(!vrx_logical_build(&d));
}

/* Projected reads of a sibling and direct reads of the parent still
 * require WAR edges. Shuffle the three disjoint producers of version 3. */
static void patch_siblings(void)
{
	vrx_region_t  dst = bytes(42, 0, 20);
	vrx_version_t v[] = {
	{.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = bytes(41, 0, 20)},
	{.id = 2, .origin = VRX_IMPORTED_INITIALIZED, .extent = dst},
	{.id = 3, .previous = 2, .extent = dst},
	{.id = 4, .previous = 2, .extent = dst}};
	vrx_access_t uses[] = {
	transfer(1, VRX_READ, 0, 4), transfer(3, VRX_WRITE, 8, 4),
	transfer(1, VRX_READ, 4, 4), transfer(3, VRX_WRITE, 16, 4),
	transfer(1, VRX_READ, 8, 4), transfer(3, VRX_WRITE, 0, 4),
	transfer(1, VRX_READ, 12, 4), transfer(4, VRX_WRITE, 4, 4),
	storage(3, VRX_READ, dst), storage(2, VRX_READ, bytes(42, 8, 4))};
	vrx_work_t work[]         = {copy_work(1, uses + 6), copy_work(3, uses), copy_work(4, uses + 2), copy_work(5, uses + 4),
	        {.id = 6, .kind = VRX_WORK_COMPUTE, .accesses = uses + 8, .access_count = 1, .observable = true},
	        {.id = 2, .kind = VRX_WORK_COMPUTE, .accesses = uses + 9, .access_count = 1, .observable = true}};
	work[0].observable        = true;
	vrx_logical_desc_t d      = {.versions = v, .version_count = COUNT(v), .work = work, .work_count = COUNT(work)};
	vrx_dependency_t   deps[] = {{2, 3, VRX_DEP_WAR}, {3, 6, VRX_DEP_RAW}, {4, 6, VRX_DEP_RAW}, {5, 6, VRX_DEP_RAW}, {6, 1, VRX_DEP_WAR}};
	verify(&d, (vrx_work_id_t[]){2, 3, 4, 5, 6, 1}, 6, deps, COUNT(deps));
	uses[5].range = bytes(42, 8, 4);
	reject(&d, "ambiguous writes", "#3", "#5");
}

/* Exhaust every combination of three nonempty updates to three words.
 * The reader selects one word after update two. Replay the scheduled
 * writers against an independent per-word model in declaration order. */
static void partial_ranges(void)
{
	static const unsigned spans[][2] = {{0, 1}, {1, 1}, {2, 1}, {0, 2}, {1, 2}, {0, 3}};
	vrx_region_t          dst        = bytes(4, 0, 12);
	vrx_version_t         v[]        = {
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = dst},
    {.id = 2, .previous = 1, .extent = dst},
    {.id = 3, .previous = 2, .extent = dst},
    {.id = 4, .previous = 3, .extent = dst},
    {.id = 5, .origin = VRX_IMPORTED_INITIALIZED, .extent = bytes(5, 0, 12)}};
	vrx_access_t       uses[7];
	vrx_work_t         work[] = {copy_work(3, uses), copy_work(2, uses + 2), copy_work(1, uses + 4),
	        {.id = 4, .kind = VRX_WORK_COMPUTE, .accesses = uses + 6, .access_count = 1, .observable = true}};
	vrx_logical_desc_t d      = {.versions = v, .version_count = COUNT(v), .work = work, .work_count = COUNT(work), .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 4}, .root_count = 1};
	enum { N = COUNT(spans) };
	for (unsigned trial = 0; trial < 3 * N * N * N; ++trial) {
		unsigned read = trial % 3, code = trial / 3, intermediate = 0;
		unsigned expected[3] = {0}, actual[3] = {0};
		for (unsigned i = 0; i < 3; ++i, code /= N) {
			unsigned first = spans[code % N][0], count = spans[code % N][1];
			uses[i * 2]     = transfer(5, VRX_READ, 0, count * 4);
			uses[i * 2 + 1] = transfer(i + 2, VRX_WRITE, first * 4, count * 4);
			for (unsigned j = first; j < first + count; ++j)
				expected[j] = work[i].id;
			if (i == 1)
				intermediate = expected[read];
		}
		uses[6]          = storage(3, VRX_READ, bytes(4, read * 4, 4));
		vrx_logical_t *l = vrx_logical_build(&d);
		assert(l);
		vrx_graph_t *g = checked_graph(l);
		assert(g);
		unsigned seen        = 0;
		unsigned first[5][3] = {0}, last[5][3] = {0};
		for (size_t i = 0; i < g->live_count; ++i) {
			const vrx_work_t *w = g->schedule[i]->work;
			seen |= 1u << w->id;
			if (w->id == 4) {
				assert(actual[read] == intermediate);
				last[intermediate ? 4 - intermediate : 0][read] = i + 1;
				continue;
			}
			vrx_buffer_slice_t range = w->accesses[1].range.buffer;
			for (unsigned j = 0; j < range.byte_size / 4; ++j) {
				unsigned word          = range.byte_offset / 4 + j;
				actual[word]           = w->id;
				first[4 - w->id][word] = last[4 - w->id][word] = i + 1;
				last[4][j]                                     = i + 1; /* Copy source at entry. */
			}
		}
		unsigned needed = (1u << 4) | (1u << intermediate);
		for (unsigned j = 0; j < 3; ++j) {
			assert(actual[j] == expected[j]);
			needed |= 1u << expected[j];
			last[expected[j] ? 4 - expected[j] : 0][j] = g->live_count + 1;
			for (unsigned k = 0; k < COUNT(v); ++k)
				check_bytes(g, v[k].id, 4 * j, 4, first[k][j], last[k][j]);
		}
		assert(seen == (needed & ~1u)); /* Zero denotes the initialized import. */
		vrx_graph_free(g);
		vrx_logical_free(l);
	}
}

static void reuse(void)
{
	vrx_version_t v[]    = {{.id = 87, .extent = bytes(15, 8, 8)}, {.id = 1, .extent = bytes(15, 12, 8)}};
	vrx_access_t  uses[] = {storage(87, VRX_WRITE, (vrx_region_t){0}), storage(87, VRX_READ, (vrx_region_t){0}),
	 storage(1, VRX_WRITE, (vrx_region_t){0})};
	vrx_work_t    work[] = {
    {.id = 8, .name = "Old", .kind = VRX_WORK_COMPUTE, .accesses = uses, .access_count = 1},
    {.id = 9, .name = "Inspect", .kind = VRX_WORK_COMPUTE, .accesses = uses + 1, .access_count = 1, .observable = true},
    {.id = 2, .name = "Replace", .kind = VRX_WORK_COMPUTE, .accesses = uses + 2, .access_count = 1, .observable = true}};
	vrx_edge_t         edges[] = {{8, 2}, {2, 9}};
	vrx_logical_desc_t d       = {.versions = v, .version_count = 2, .work = work, .work_count = 3, .edges = edges};
	verify(&(vrx_logical_desc_t){0}, NULL, 0, NULL, 0);
	reject(&d, "ambiguous writes", "Old", "Replace");
	d.edge_count            = 1;
	vrx_dependency_t deps[] = {{8, 2, VRX_DEP_ORDER | VRX_DEP_WAW}, {8, 9, VRX_DEP_RAW}, {9, 2, VRX_DEP_WAR}};
	verify(&d, (vrx_work_id_t[]){8, 9, 2}, 3, deps, 3);
	d.edge_count = 2;
	reject(&d, "cycle", "Inspect", "Replace");
	d.edge_count = 0;
	d.roots      = (vrx_root_t[]){{VRX_ROOT_EXPORT, 87}, {VRX_ROOT_READBACK, 1}};
	d.root_count = 2;
	reject(&d, "ambiguous writes", "Old", "Replace");
	d.root_count                   = 0;
	v[1].extent.buffer.byte_offset = 16;
	verify(&d, (vrx_work_id_t[]){2, 8, 9}, 3, &deps[1], 1);
	v[1].extent.buffer.byte_offset = 12;
	v[1].extent.buffer.buffer.id   = 16;
	verify(&d, (vrx_work_id_t[]){2, 8, 9}, 3, &deps[1], 1);

	/* Initial values precede every writer. A potential write is still
	 * destructive, even though it cannot satisfy a read. */
	v[1].extent.buffer.buffer.id = 15;
	v[0].origin                  = VRX_IMPORTED_INITIALIZED;
	work[0].access_count         = 0;
	uses[2].intent               = VRX_MAY_WRITE;
	verify(&d, (vrx_work_id_t[]){9, 2}, 2, &deps[2], 1);
	d.root_count = 1;
	reject(&d, "initialized root", "Replace", "87");
	work[1].observable = work[2].observable = false;
	verify(&d, NULL, 0, NULL, 0);
}

/* Two sets of reused bytes. The old reader must precede replacement of
 * the second set, which proves the order of writes to the first set. */
static void linked_reuse(void)
{
	vrx_version_t versions[] = {
	{.id = 1, .extent = bytes(10, 0, 4)}, {.id = 2, .extent = bytes(10, 0, 4)},
	{.id = 3, .extent = bytes(20, 0, 4)}, {.id = 4, .extent = bytes(20, 0, 4)}};
	vrx_region_t whole  = {0};
	vrx_access_t uses[] = {
	storage(3, VRX_WRITE, whole), storage(3, VRX_READ, whole), storage(1, VRX_WRITE, whole),
	storage(4, VRX_WRITE, whole), storage(2, VRX_WRITE, whole)};
	vrx_work_t work[] = {
	{.id = 7, .name = "Source", .kind = VRX_WORK_COMPUTE, .accesses = uses, .access_count = 1},
	{.id = 5, .name = "Read old", .kind = VRX_WORK_COMPUTE, .accesses = uses + 1, .access_count = 2, .observable = true},
	{.id = 3, .name = "Overwrite", .kind = VRX_WORK_COMPUTE, .accesses = uses + 3, .access_count = 2}};
	vrx_logical_desc_t d      = {.versions = versions, .version_count = COUNT(versions), .work = work, .work_count = COUNT(work), .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 4}, .root_count = 1};
	vrx_dependency_t   deps[] = {{5, 3, VRX_DEP_WAR | VRX_DEP_WAW}, {7, 3, VRX_DEP_WAW}, {7, 5, VRX_DEP_RAW}};
	verify(&d, (vrx_work_id_t[]){7, 5, 3}, 3, deps, COUNT(deps));

	/* A reader cannot simultaneously observe the old and new bytes. */
	uses[2] = storage(4, VRX_READ, whole);
	reject(&d, "cycle", "Read old", "Overwrite");
	/* Cycle purely through selected versions, even with no roots. */
	d.root_count            = 0;
	work[1].observable      = false;
	uses[4]                 = storage(3, VRX_READ, whole);
	vrx_access_t producer[] = {uses[0], storage(4, VRX_READ, whole)};
	work[0].accesses        = producer;
	work[0].access_count    = 2;
	reject(&d, "cycle", "Source", "Overwrite");
}

static vrx_region_t image(uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint32_t aspect)
{
	return (vrx_region_t){.kind = VRX_TEXTURE_RANGE, .texture = {{22}, mip, mips, layer, layers, aspect}};
}

static void subresources(void)
{
	vrx_version_t v[] = {
	{.id = 6, .extent = image(1, 2, 3, 4, VRX_ASPECT_DEPTH | VRX_ASPECT_STENCIL)},
	{.id = 7, .extent = image(2, 1, 4, 2, VRX_ASPECT_DEPTH)}};
	vrx_access_t uses[] = {
	storage(6, VRX_WRITE, image(1, 1, 3, 4, VRX_ASPECT_DEPTH)),
	storage(6, VRX_WRITE, image(2, 1, 3, 2, VRX_ASPECT_DEPTH)),
	storage(6, VRX_WRITE, image(2, 1, 5, 2, VRX_ASPECT_DEPTH)),
	storage(6, VRX_WRITE, image(1, 2, 3, 4, VRX_ASPECT_STENCIL)),
	storage(6, VRX_READ, (vrx_region_t){0}), storage(7, VRX_WRITE, (vrx_region_t){0})};
	vrx_work_t work[COUNT(uses)];
	for (unsigned i = 0; i < COUNT(uses); ++i)
		work[i] = (vrx_work_t){.id = 1 + i, .kind = VRX_WORK_COMPUTE, .accesses = &uses[i], .access_count = 1};
	work[4].observable        = true;
	work[4].name              = "Sample";
	vrx_logical_desc_t d      = {.versions = v, .version_count = 2, .work = work, .work_count = COUNT(work), .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 7}, .root_count = 1};
	vrx_dependency_t   deps[] = {{1, 5, VRX_DEP_RAW}, {2, 5, VRX_DEP_RAW}, {2, 6, VRX_DEP_WAW}, {3, 5, VRX_DEP_RAW},
	  {3, 6, VRX_DEP_WAW}, {4, 5, VRX_DEP_RAW}, {5, 6, VRX_DEP_WAR}};
	verify(&d, (vrx_work_id_t[]){1, 2, 3, 4, 5, 6}, 6, deps, COUNT(deps));
	vrx_logical_t *l = vrx_logical_build(&d);
	vrx_graph_t   *g = checked_graph(l);
	assert(g);
	for (unsigned mip = 1; mip <= 2; ++mip)
		for (unsigned layer = 3; layer < 7; ++layer) {
			check_use(g, 6, mip, layer, VRX_ASPECT_DEPTH, mip == 1 ? 1 : layer < 5 ? 2 :
			                                                                         3,
			5);
			check_use(g, 6, mip, layer, VRX_ASPECT_STENCIL, 4, 5);
			bool replaced = mip == 2 && layer >= 4 && layer < 6;
			check_use(g, 7, mip, layer, VRX_ASPECT_DEPTH, replaced ? 6 : 0, replaced ? 7 : 0);
		}
	vrx_graph_free(g);
	vrx_logical_free(l);
	uses[3].range.texture.layer_count = 3;
	reject(&d, "missing producer", "Sample", "version 6");
	uses[3].range.texture.layer_count = 4;
	uses[1].range.texture.layer_count = 1;
	reject(&d, "missing producer", "Sample", "version 6");
	uses[1].range.texture.layer_count = 3;
	reject(&d, "ambiguous writes", "#2", "#3");
}

/* A single pair can carry both a liveness requirement and an order that
 * must survive even when its reader is removed. */
static void combined_reasons(void)
{
	vrx_version_t v      = {.id = 31, .extent = bytes(12, 0, 60)};
	vrx_access_t  uses[] = {
    storage(31, VRX_WRITE, v.extent),
    storage(31, VRX_READ, bytes(12, 0, 40)),
    storage(31, VRX_READ, bytes(12, 32, 28))};
	vrx_work_t work[] = {
	{.id = 1, .kind = VRX_WORK_COMPUTE, .observable = true},
	{.id = 2, .name = "Reader", .kind = VRX_WORK_COMPUTE, .accesses = uses + 1, .access_count = 2, .observable = true},
	{.id = 3, .name = "Writer", .kind = VRX_WORK_COMPUTE, .accesses = uses, .access_count = 1}};
	vrx_edge_t         edges[] = {{3, 2}, {2, 1}, {2, 3}};
	vrx_logical_desc_t d       = {.versions = &v, .version_count = 1, .work = work, .work_count = 3, .edges = edges, .edge_count = 2};
	vrx_dependency_t   deps[]  = {{2, 1, VRX_DEP_ORDER}, {3, 2, VRX_DEP_ORDER | VRX_DEP_RAW}};
	verify(&d, (vrx_work_id_t[]){3, 2, 1}, 3, deps, 2);
	work[1].observable = false;
	work[2].observable = true;
	verify(&d, (vrx_work_id_t[]){3, 1}, 2, &(vrx_dependency_t){3, 1, VRX_DEP_ORDER}, 1);

	/* Even a dead reader must pass coverage and cycle validation. */
	d.edge_count = 3;
	reject(&d, "cycle", "Reader", "Writer");
	d.edge_count  = 2;
	uses[0].range = bytes(12, 0, 56);
	reject(&d, "missing producer", "Reader", "31");
	uses[0].range          = v.extent;
	vrx_logical_t *logical = vrx_logical_build(&d);
	assert(logical);
	vrx_graph_t *first = checked_graph(logical);
	assert(first);
	vrx_graph_t *second = checked_graph(logical);
	assert(second && second->live_count == 2);
	vrx_graph_free(second);
	assert(first->live_count == 2 && first->schedule[0]->work->id == 3 && first->schedule[1]->work->id == 1);
	assert(first->dependency_count == 1 && first->dependencies[0].reasons == VRX_DEP_ORDER);
	assert(first->schedule[0]->accesses[0].range.buffer.byte_size == 60);
	vrx_graph_free(first);
	vrx_logical_free(logical);
}

/* Both operations use two buffers. B reads and replaces A's result, and
 * also overwrites an entry value that A reads. Check each overlap alone. */
static void combined_hazards(void)
{
	vrx_version_t v[] = {
	{.id = 1, .extent = bytes(4, 0, 32)},
	{.id = 2, .extent = bytes(4, 16, 16)},
	{.id = 3, .origin = VRX_IMPORTED_INITIALIZED, .extent = bytes(5, 0, 32)},
	{.id = 4, .extent = bytes(5, 16, 16)}};
	vrx_access_t uses[] = {
	storage(3, VRX_READ, bytes(5, 0, 20)), storage(1, VRX_WRITE, v[0].extent),
	storage(1, VRX_READ, bytes(4, 12, 12)), storage(2, VRX_WRITE, v[1].extent),
	storage(4, VRX_WRITE, v[3].extent)};
	vrx_work_t work[] = {
	{.id = 1, .kind = VRX_WORK_COMPUTE, .accesses = uses + 2, .access_count = 3, .observable = true},
	{.id = 2, .kind = VRX_WORK_COMPUTE, .accesses = uses, .access_count = 2}};
	vrx_edge_t         edge = {2, 1};
	vrx_logical_desc_t d    = {.versions = v, .version_count = COUNT(v), .work = work, .work_count = COUNT(work), .edges = &edge, .edge_count = 1};
	vrx_dependency_t   dep  = {2, 1, VRX_DEP_ORDER | VRX_DEP_RAW | VRX_DEP_WAR | VRX_DEP_WAW};
	verify(&d, (vrx_work_id_t[]){2, 1}, 2, &dep, 1);
	uses[0].range.buffer.byte_size = 16;
	dep.reasons &= ~VRX_DEP_WAR;
	verify(&d, (vrx_work_id_t[]){2, 1}, 2, &dep, 1);
	v[1].extent = uses[3].range = bytes(4, 32, 16);
	dep.reasons &= ~VRX_DEP_WAW;
	verify(&d, (vrx_work_id_t[]){2, 1}, 2, &dep, 1);
}

static void sequencing(void)
{
	vrx_render_group_t render = {0};
	vrx_work_t         work[] = {
    {.id = 1, .name = "Downstream", .kind = VRX_WORK_RENDER, .render = &render, .observable = true},
    {.id = 3, .name = "Middle", .kind = VRX_WORK_RENDER, .render = &render},
    {.id = 9, .name = "First", .kind = VRX_WORK_RENDER, .render = &render, .observable = true}};
	vrx_work_id_t       ids[]    = {9, 3, 1};
	vrx_logical_phase_t phases[] = {{4, VRX_PHASE_STRICT, ids, 2}, {2, VRX_PHASE_STRICT, ids + 2, 1}};
	vrx_logical_desc_t  d        = {.work = work, .work_count = 3, .passes = &(vrx_logical_pass_t){20, phases, 2}, .pass_count = 1};
	verify(&d, (vrx_work_id_t[]){9, 1}, 2, &(vrx_dependency_t){9, 1, VRX_DEP_ORDER}, 1);
	work[0].observable = work[2].observable = false;
	verify(&d, NULL, 0, NULL, 0);
	d.edges      = &(vrx_edge_t){3, 9};
	d.edge_count = 1;
	reject(&d, "cycle", "Middle", "First");
}

/* No recursion limit or fixed pass table. A reversed chain includes
 * long runs of dead operations between two required effects. */
static void chain(void)
{
	enum { N = 8192 };
	vrx_work_t *work  = calloc(N, sizeof(*work));
	vrx_edge_t *edges = calloc(N - 1, sizeof(*edges));
	assert(work && edges);
	for (uint32_t i = 0; i < N; ++i) {
		work[i] = (vrx_work_t){.id = i + 1, .kind = VRX_WORK_COMPUTE, .observable = !i || i == N - 1};
		if (i)
			edges[i - 1] = (vrx_edge_t){i + 1, i};
	}
	vrx_logical_desc_t d = {.work = work, .work_count = N, .edges = edges, .edge_count = N - 1};
	verify(&d, (vrx_work_id_t[]){N, 1}, 2, &(vrx_dependency_t){N, 1, VRX_DEP_ORDER}, 1);
	free(edges);
	free(work);
}

int main(void)
{
	variable();
	indirect();
	branches();
	coverage();
	partial_updates();
	patch_siblings();
	partial_ranges();
	reuse();
	linked_reuse();
	subresources();
	combined_reasons();
	combined_hazards();
	sequencing();
	chain();
}
