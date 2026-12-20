#include "probe.h"
#ifdef LIVE_ONLY
#include "graph/execution.h"
#endif
#include "vrx/vrx_graph.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef FAULTS
#include <sys/resource.h>
#endif

enum pattern { REPEAT,
	MATCH,
	IN,
	OUT,
	DENSE,
	REUSE,
	BRIDGE };
typedef struct {
	const char  *name;
	enum pattern pattern;
	uint32_t     writers, renders, draws, share;
} scenario_t;

static const scenario_t small   = {"read1", REPEAT, 1, 1, 1, 1};
static const scenario_t large   = {"read100k", REPEAT, 1, 1, 100000, 1};
static const scenario_t dense   = {"dense", DENSE, 128, 128, 16384, 1};
static const scenario_t cases[] = {
small,
{"read1k", REPEAT, 1, 1, 1000, 1},
{"read10k", REPEAT, 1, 1, 10000, 1},
large,
{"groups1", REPEAT, 1, 1, 256, 1},
{"groups16", REPEAT, 1, 16, 256, 1},
{"groups256", REPEAT, 1, 256, 256, 1},
{"match", MATCH, 256, 256, 256, 1},
{"fan_in", IN, 256, 256, 256, 1},
{"fan_out", OUT, 256, 256, 256, 1},
{"separate", REUSE, 64, 1, 256, 1},
{"share8", REUSE, 64, 1, 256, 8},
{"share64", REUSE, 64, 1, 256, 64},
{"chain", REUSE, 8192, 1, 256, 1},
{"bridge", BRIDGE, 8192, 1, 256, 1},
dense,
};

typedef struct {
	vrx_logical_desc_t   desc;
	vrx_work_t          *work;
	vrx_version_t       *versions;
	vrx_access_t        *writes;
	vrx_logical_pass_t  *passes;
	vrx_logical_phase_t *phases;
	vrx_render_group_t  *renders;
	vrx_logical_draw_t  *draws;
	vrx_edge_t          *edges;
	vrx_work_id_t       *members, *order;
	vrx_dependency_t    *deps;
	uint32_t             live, pairs;
} fixture_t;

static void release(fixture_t f)
{
	free(f.work);
	free(f.versions);
	free(f.writes);
	free(f.passes);
	free(f.phases);
	free(f.renders);
	free(f.draws);
	free(f.edges);
	free(f.members);
	free(f.order);
	free(f.deps);
}

static void expect(fixture_t *f, uint32_t a, uint32_t b, uint32_t reasons)
{
	f->deps[f->pairs++] = (vrx_dependency_t){a, b, reasons};
}

/* Expected live order and sorted reasons follow directly from the shape.
 * REPEAT assigns the writer the largest ID so a lost edge changes order. */
static fixture_t make(scenario_t s)
{
	uint32_t  n = s.writers, r = s.renders;
	bool      chain = s.pattern == REUSE || s.pattern == BRIDGE;
	fixture_t f     = {0};
#define ALLOC(member, count)                       \
	f.member = calloc((count), sizeof(*f.member)); \
	assert(f.member)
	ALLOC(work, n + r);
	ALLOC(versions, n);
	ALLOC(writes, n);
	ALLOC(passes, r);
	ALLOC(phases, r);
	ALLOC(renders, r);
	ALLOC(draws, s.draws);
	ALLOC(edges, n);
	ALLOC(members, r);
	ALLOC(order, n + r);
	ALLOC(deps, s.draws + n * s.share + 1);
#undef ALLOC
	f.desc = (vrx_logical_desc_t){.work = f.work, .work_count = n + r, .versions = f.versions, .version_count = n, .passes = f.passes, .pass_count = r, .edges = f.edges, .edge_count = chain ? n - 1 : 0};
	for (uint32_t i = 0; i < n; ++i) {
		uint32_t id   = s.pattern == REPEAT ? r + 1 : i + 1;
		bool     live = s.pattern != BRIDGE || i == 0 || i == n - 1;
		f.versions[i] = (vrx_version_t){.id = i + 1, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {{1 + i / s.share}, 0, 60}}};
		f.writes[i]   = (vrx_access_t){.version = i + 1, .role = VRX_ACCESS_STORAGE, .stage = VRX_STAGE_COMPUTE, .intent = VRX_WRITE};
		f.work[i]     = (vrx_work_t){.id = id, .kind = VRX_WORK_COMPUTE, .name = "Write", .accesses = f.writes + i, .access_count = 1, .observable = live && s.pattern != REPEAT};
		if (live)
			f.order[f.live++] = id;
		if (chain && i + 1 < n)
			f.edges[i] = (vrx_edge_t){id, id + 1};
		switch (s.pattern) {
		case BRIDGE:
			if (!i)
				expect(&f, 1, n, VRX_DEP_ORDER);
			break;
		case REUSE:
			for (uint32_t j = i + 1; j < n && (j == i + 1 || j / s.share == i / s.share); ++j)
				expect(&f, id, j + 1, (j == i + 1 ? VRX_DEP_ORDER : 0) | (j / s.share == i / s.share ? VRX_DEP_WAW : 0));
			break;
		case MATCH:
		case IN:
			expect(&f, id, n + 1 + (s.pattern == MATCH ? i : 0), VRX_DEP_RAW);
			break;
		case REPEAT:
		case OUT:
		case DENSE:
			if (!i || s.pattern == DENSE)
				for (uint32_t j = 0; j < r; ++j)
					expect(&f, id, 1 + j + (s.pattern == REPEAT ? 0 : n), VRX_DEP_RAW);
			break;
		}
	}
	if (chain)
		expect(&f, n, n + 1, VRX_DEP_RAW);
	for (uint32_t i = 0; i < s.draws; ++i) {
		uint32_t writer = chain ? n - 1 : s.pattern == OUT ? 0 :
		                                                     i % n;
		f.draws[i]      = (vrx_logical_draw_t){.vertices = writer + 1,
		     .geometry                                   = {.vertices = f.versions[writer].extent.buffer, .vertex_stride = 20, .count = 3}};
	}
	for (uint32_t i = 0; i < r; ++i) {
		uint32_t id       = 1 + i + (s.pattern == REPEAT ? 0 : n);
		uint32_t count    = s.pattern == IN ? (i ? 0 : s.draws) : s.draws / r;
		f.members[i]      = id;
		f.order[f.live++] = id;
		f.phases[i]       = (vrx_logical_phase_t){id, VRX_PHASE_STRICT, f.members + i, 1};
		f.passes[i]       = (vrx_logical_pass_t){id, f.phases + i, 1};
		f.renders[i]      = (vrx_render_group_t){.draws = f.draws + i * count, .draw_count = count};
		f.work[n + i]     = (vrx_work_t){.id = id, .kind = VRX_WORK_RENDER, .name = "Draw", .render = f.renders + i, .observable = true};
	}
	return f;
}

static uint32_t shuffle(fixture_t *f, uint32_t state)
{
#define MIX(member, count)                                                 \
	do {                                                                   \
		for (uint32_t i = (count); i > 1; --i) {                           \
			state                        = 1664525u * state + 1013904223u; \
			uint32_t               j     = state % i;                      \
			__typeof__(*f->member) saved = f->member[j];                   \
			f->member[j]                 = f->member[i - 1];               \
			f->member[i - 1]             = saved;                          \
		}                                                                  \
	} while (0)
	MIX(work, f->desc.work_count);
	MIX(versions, f->desc.version_count);
	MIX(passes, f->desc.pass_count);
	MIX(edges, f->desc.edge_count);
#undef MIX
	return state;
}

static size_t check(const fixture_t *f, const vrx_logical_t *l, const vrx_graph_t *g)
{
	assert(g && g->live_count == f->live && g->dependency_count == f->pairs);
	size_t accesses = 0;
	for (uint32_t i = 0; i < f->desc.work_count; ++i) {
		const vrx_work_group_t *group = l->groups + i;
		const vrx_work_t       *w     = group->work;
		assert(w == f->work + i && group->access_count == (w->render ? w->render->draw_count : 1));
		accesses += group->access_count;
		for (size_t j = 0; j < group->access_count; ++j) {
			const vrx_access_t *a = group->accesses + j;
			assert(a->range.kind == VRX_BUFFER_RANGE && a->range.buffer.byte_offset == 0 && a->range.buffer.byte_size == 60);
			if (w->render) {
				const vrx_logical_draw_t *draw = w->render->draws + j;
				assert(a->version == draw->vertices && a->range.buffer.buffer.id == draw->geometry.vertices.buffer.id);
				assert(a->role == VRX_ACCESS_VERTEX && a->stage == VRX_STAGE_INPUT && a->intent == VRX_READ);
			} else {
				assert(a->version == w->accesses->version && a->role == VRX_ACCESS_STORAGE && a->stage == VRX_STAGE_COMPUTE && a->intent == VRX_WRITE);
			}
		}
	}
	for (uint32_t i = 0; i < f->live; ++i)
		assert(g->schedule[i]->work->id == f->order[i]);
	for (uint32_t i = 0; i < f->pairs; ++i) {
		vrx_dependency_t a = g->dependencies[i], b = f->deps[i];
		assert(a.before == b.before && a.after == b.after && a.reasons == b.reasons);
	}
	return accesses;
}

#ifndef AUDIT
static uint64_t now(void)
{
	struct timespec t;
	int             rc = clock_gettime(CLOCK_MONOTONIC, &t);
	assert(!rc);
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
#endif
#ifdef PROFILE
static enum stage stage;
static uint64_t   last, elapsed[STAGES];

void mark_stage(enum stage next)
{
	uint64_t t = now();
	elapsed[stage] += t - last;
	stage = next;
	last  = t;
}
#endif

static void trial(fixture_t *f, const char *label, int i, uint32_t seed)
{
#ifdef FAULTS
	struct rusage before, after;
	int           rc = getrusage(RUSAGE_SELF, &before);
	assert(!rc);
#endif
#ifdef AUDIT
	audit_begin();
#else
#ifdef PROFILE
	stage = EXPAND;
	memset(elapsed, 0, sizeof(elapsed));
#endif
	uint64_t start = now();
#ifdef PROFILE
	last = start;
#endif
#endif
	vrx_logical_t *l = vrx_logical_build(&f->desc);
	mark_stage(DEPEND);
#ifdef LIVE_ONLY
	vrx_execution_t *live = vrx_execution_build(l);
#else
	vrx_graph_t *g = vrx_graph_build(l);
#endif
#ifndef AUDIT
	uint64_t end = now();
#endif
#ifdef FAULTS
	rc = getrusage(RUSAGE_SELF, &after);
	assert(!rc);
#endif
#ifdef LIVE_ONLY
	/* Verify against the public pairs and fixture outside the clock. */
	assert(live && live->count == f->live);
	for (uint32_t j = 0; j < live->count; ++j)
		assert(l->groups[live->steps[j].group].work->id == f->order[j]);
	free(live);
	vrx_graph_t *g = vrx_graph_build(l);
#endif
	if (!g)
		fprintf(stderr, "%s: %s\n", label, vrx_logical_error());
	size_t accesses = check(f, l, g);
	if (i >= 0) {
		printf("%s,%d,%u,%zu,%u,%zu", label, i, seed, accesses, g->live_count, g->dependency_count);
#ifdef AUDIT
		audit_end();
#else
		printf(",%" PRIu64, end - start);
#ifdef FAULTS
		printf(",%ld,%ld", after.ru_minflt - before.ru_minflt, after.ru_majflt - before.ru_majflt);
#endif
#ifdef PROFILE
		assert(stage == CLEANUP);
		elapsed[stage] += end - last;
		for (unsigned j = 0; j < STAGES; ++j)
			printf(",%" PRIu64, elapsed[j]);
#endif
#endif
		puts("");
	}
	vrx_graph_free(g);
	vrx_logical_free(l);
}

static void series(scenario_t s, const char *label, bool cold)
{
	fixture_t f    = make(s);
	uint32_t  seed = 42;
#ifdef AUDIT
	const int trials = 1;
#else
	const int trials = 101;
#endif
	for (int i = -1; i < trials; ++i) {
		if (cold)
			reset_workspace();
		seed = shuffle(&f, seed);
		trial(&f, label, i, seed);
	}
	release(f);
}

#ifdef AUDIT
/* Exercise every nonempty scratch request, including growth after earlier
 * links have been built. Retry in the same workspace with a result held. */
static void retries(void)
{
	fixture_t f = make((scenario_t){"retry", REUSE, 32, 1, 16, 32});
	shuffle(&f, 19);
	audit_begin();
	vrx_logical_t *held  = vrx_logical_build(&f.desc);
	vrx_graph_t   *first = vrx_graph_build(held);
	assert(first);
	for (unsigned i = 1;; ++i) {
		reset_workspace();
		audit_begin();
		fail_request(i);
		vrx_logical_t *l = vrx_logical_build(&f.desc);
		vrx_graph_t   *g = l ? vrx_graph_build(l) : NULL;
		if (g) {
			assert(i > 1);
			check(&f, l, g);
			vrx_graph_free(g);
			vrx_logical_free(l);
			fprintf(stderr, "%u scratch failures and retries passed\n", i - 1);
			break;
		}
		assert(*vrx_logical_error());
		vrx_logical_free(l);
		trial(&f, "retry", -1, 19);
		check(&f, held, first);
	}
	vrx_graph_free(first);
	vrx_logical_free(held);
	release(f);
}
#endif

int main(void)
{
	printf("case,trial,seed,accesses,live,published");
#ifdef AUDIT
	audit_header();
	retries();
#elif defined(PROFILE)
	printf(",wall_ns,expand_ns,dependencies_ns,cull_ns,schedule_ns,publish_ns,cleanup_ns");
#elif defined(FAULTS)
	printf(",wall_ns,minor,major");
#else
	printf(",wall_ns");
#endif
	puts("");
	for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
		reset_workspace();
		series(cases[i], cases[i].name, false);
	}
	/* Force fresh scratch on every cold trial, then measure the small
	 * case with that same last peak still retained. */
	series(dense, "cold_dense", true);
	series(small, "after_dense", false);
	series(large, "cold100k", true);
	series(small, "after100k", false);
	reset_workspace();
	return 0;
}
