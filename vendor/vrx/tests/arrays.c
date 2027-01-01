#include "../src/core/array.h"
#include "../src/core/layout.h"
#include "../src/rendering/recording/declarations.h"
#include "plan_inputs.h"
#include "../src/rendering/backend/internal.h"
#include "../src/rendering/compiler/plan.h"
#include "../src/rendering/constraints/internal.h"
#include "../src/rendering/resources/transient.h"
#include <assert.h>
#include <string.h>

/* Fail the named live allocation once. The linker replaces realloc
 * after optimization, including calls inlined into this translation
 * unit. Reload the observations written by the replacement. */
static void *volatile reject;
static volatile bool     reject_bridge;
static size_t            rejected_bytes;
static vrx_recording_t  *relocate;
static volatile unsigned calls;

/* The first empty column can require padding after the last pointer.
 * Use the ABI's offset independently of the join layout helper. */
typedef struct {
	vrx_joined_t     header;
	vrx_work_input_t payloads[];
} empty_join_t;

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *old, size_t bytes)
{
	++calls;
	assert(bytes);
	if (reject_bridge && old && bytes == 32 * sizeof(work_arc)) {
		reject_bridge = false;
		return NULL;
	}
	if (reject && old == reject) {
		rejected_bytes = bytes;
		reject         = NULL;
		return NULL;
	}
	if (relocate && old == relocate->joined) {
		assert(bytes > relocate->graph_capacity);
		void *next = malloc(bytes);
		assert(next && next != old);
		memcpy(next, old, relocate->graph_capacity);
		free(old);
		relocate = NULL;
		return next;
	}
	return __real_realloc(old, bytes);
}

static void layout(void)
{
	size_t bytes = 1, start = 0;
	assert(VRX_LAYOUT_COLUMN(bytes, start, uint32_t, 0));
	assert(start == _Alignof(uint32_t) && bytes == start);
	assert(VRX_LAYOUT_COLUMN(bytes, start, uint32_t, 3));
	assert(start == _Alignof(uint32_t) && bytes == start + 3 * sizeof(uint32_t));
	bytes = 0;
	assert(VRX_LAYOUT_COLUMN(bytes, start, unsigned char, SIZE_MAX) && !start && bytes == SIZE_MAX);
	assert(!vrx_layout_append(&bytes, &start, 0, 1, 2)); /* Padding alone overflows. */
	assert(!vrx_layout_append(&bytes, &start, 1, 1, 1));
	assert(bytes == SIZE_MAX && !start);
	bytes = 1;
	assert(!vrx_layout_append(&bytes, &start, SIZE_MAX - 1, 1, 2));
	assert(!vrx_layout_append(&bytes, &start, SIZE_MAX / 2 + 1, 2, 1));
	assert(!vrx_layout_append(&bytes, &start, 1, 0, 1));
	assert(!vrx_layout_append(&bytes, &start, 1, 1, 0));
	assert(!vrx_layout_append(&bytes, &start, 1, 1, 3));
	assert(!vrx_layout_append(&bytes, &start, 1, 1, 2 * _Alignof(max_align_t)));
	assert(bytes == 1 && !start);
}

/* Exercise the actual declaration bound without running graph analysis
 * on thousands of unrelated clears of the same target. */
static void group_limit(vrx_backend_t *b)
{
	enum { LIMIT = 65536 };
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){2, 1, 8 * 1024 * 1024}));
	vrx_texture_view_t target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_recording_t   *r      = f.recording;
	for (unsigned n = LIMIT; n <= LIMIT + 1; ++n) {
		assert(vrx_backend_begin(b) && vrx_frame_begin_graph(&f, b->resources, &b->ring, target));
		for (unsigned i = 1; i <= n; ++i)
			assert(vrx_graph_render(vrx_frame_encoder(&f, i % 2), &(vrx_graph_render_t){.id = i, .color.output = i}));
		vrx_uploads_prepare(b->ring.uploads, true);
		vrx_snapshot_t snapshot;
		vrx_registry_resolve(b->resources, &snapshot);
		vrx_compile_stats_t stats  = {0};
		unsigned            before = calls;
		bool                ok     = vrx_recording_join_inputs(r, NULL, NULL, 0, &snapshot, &stats);
		if (n == LIMIT) {
			assert(ok && calls == before + 1 && r->group_count == LIMIT);
			assert(r->joined->desc.pass_count == LIMIT && r->joined->names[2 * LIMIT - 1].id == LIMIT);
		} else {
			assert(!ok && calls == before && !r->group_count);
			assert(strstr(vrx_logical_error(), "graph declaration limit exceeded"));
		}
		assert(vrx_backend_cancel(b));
	}
	vrx_frame_fini(&f);
}

static vrx_execution_plan_t *draw_plan(void)
{
	const vrx_version_t       v[]    = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_image(2, 2, VRX_PRODUCED), plan_buffer(3, 3, 24, VRX_PRODUCED)};
	const vrx_plan_buffer_t   rule   = {1, {0, 8, 4}, 0};
	const vrx_access_t        read   = plan_read(1, VRX_ACCESS_VERTEX);
	const vrx_attachment_t    color  = plan_color(0, 2);
	const vrx_render_group_t  render = {.attachments = &color, .attachment_count = 1};
	const vrx_access_t        copy[] = {plan_device(1, true, VRX_READ), plan_device(3, true, VRX_WRITE)};
	const vrx_work_t          work[] = {{.id = 1, .kind = VRX_WORK_COPY, .accesses = copy, .access_count = 2, .observable = true},
	         {.id = 3, .render = &render, .accesses = &read, .access_count = 1}};
	const vrx_logical_phase_t phase  = {1, VRX_PHASE_STRICT, &work[1].id, 1};
	const vrx_logical_pass_t  pass   = {1, &phase, 1};
	const vrx_root_t          root   = {VRX_ROOT_PRESENT, 2};
	const vrx_root_set_t      set    = {&root, 1};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 3, .buffers = &rule, .buffer_count = 1, .work = work, .work_count = 2, .passes = &pass, .pass_count = 1, .choices = &set, .choice_count = 1});
}

static void plan_limits(vrx_backend_t *b)
{
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 1, 256}));
	const vrx_root_set_t  empty = {0};
	vrx_execution_plan_t *plan  = vrx_plan_compile(&(vrx_graph_definition_t){.choices = &empty, .choice_count = 1});
	assert(plan && vrx_backend_begin(b) && vrx_frame_begin_plan(&f, b->resources, &b->ring, plan, 0, (vrx_texture_view_t){0}));
	vrx_t2cmd_list_t list = {0};
	assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL) && !list.head);
	vrx_recording_t *r = f.recording;
	vrx_joined_t    *s = r->joined;
	assert(r->graph_capacity == offsetof(empty_join_t, payloads));
	assert((void *)s->payloads == (unsigned char *)s + r->graph_capacity && (void *)s->operands == (void *)s->payloads);

	/* Only size the maximum plan. Intercept growth before committing
	 * storage or reading any of the synthetic declarations. */
	vrx_logical_desc_t desc       = {.work_count = 65536, .version_count = UINT32_MAX};
	vrx_logical_t      definition = {.desc = &desc};
	vrx_snapshot_t     snapshot;
	vrx_registry_resolve(b->resources, &snapshot);
	vrx_uploads_prepare(b->ring.uploads, true);
	reject = s;
	assert(!vrx_recording_join_inputs(r, &definition, NULL, UINT32_MAX, &snapshot, &list.stats));
#if SIZE_MAX > UINT32_MAX
	assert(!reject && rejected_bytes > (size_t)UINT32_MAX * (sizeof(vrx_version_t) + sizeof(vrx_access_t)));
	assert(strstr(vrx_logical_error(), "graph join allocation failed"));
#else
	assert(reject == s && strstr(vrx_logical_error(), "graph join layout overflow"));
	reject = NULL;
#endif
	assert(r->joined == s && r->graph_capacity == offsetof(empty_join_t, payloads) && !s->desc.version_count);
	assert(vrx_backend_cancel(b));
	vrx_plan_release(plan);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&f);
}

static void join_retry(vrx_backend_t *b, bool reuse, vrx_compile_mode_t mode)
{
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){2, 1, 256}));
	vrx_buffer_handle_t dst;
	assert(vrx_buffer_create(b->resources, &(vrx_buffer_desc_t){24, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, &dst));
	vrx_recording_t      *r      = f.recording;
	vrx_t2cmd_list_t      list   = {0};
	vrx_texture_view_t    target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_execution_plan_t *plan   = reuse ? draw_plan() : NULL;
	assert(!reuse || plan);
	assert(vrx_backend_begin(b) && vrx_frame_begin_graph(&f, b->resources, &b->ring, target));
	assert(vrx_frame_compile(&f, &list, mode, NULL) && !list.head && r->graph_capacity == offsetof(empty_join_t, payloads));
	assert(vrx_backend_cancel(b));

	assert(vrx_backend_begin(b));
	assert(reuse ? vrx_frame_begin_plan(&f, b->resources, &b->ring, plan, 0, target) : vrx_frame_begin_graph(&f, b->resources, &b->ring, target));
	vrx_encoder_t e = vrx_frame_encoder(&f, 0);
	void         *v = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
	assert(v);
	memset(v, 0, 24);
	/* The fresh join encounters the render first. Plan declarations and
	 * execution put the copy first. The other worker supplies the draw. */
	vrx_encoder_t peer = vrx_frame_encoder(&f, 1);
	assert(vrx_graph_draw_array(peer, &(vrx_graph_array_t){.id = 3, .vertices = 1}));
	if (!reuse) {
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 3, .color.output = 2}));
		assert(vrx_graph_copy(peer, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 3, .observable = true}));
		assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 2));
	}
	assert(vrx_graph_buffer(peer, 3, (vrx_buffer_slice_t){dst, 0, 24}, VRX_PRODUCED));
	vrx_joined_t     *old    = r->joined;
	vrx_frame_usage_t prefix = b->ring.uploads->used;
	reject                   = old;
	assert(!vrx_frame_compile(&f, &list, mode, NULL) && !reject && strstr(vrx_logical_error(), "graph join allocation failed"));
	assert(r->joined == old && r->graph_capacity == offsetof(empty_join_t, payloads) && !old->desc.work_count);
	assert(!list.head && !list.ring && b->ring.mapped_base && b->ring.uploads->state == VRX_SEALED);
	assert(!memcmp(&prefix, &b->ring.uploads->used, sizeof(prefix)) && !vrx_graph_root(e, VRX_ROOT_PRESENT, 2));
	relocate = r;
	assert(vrx_frame_compile(&f, &list, mode, NULL) && !relocate && list.stats.emitted_draws == 1);
	vrx_validated_frame_t checked;
	assert(!vrx_validate_commands(b, &list, &checked));
	vrx_joined_t *s    = r->joined;
	size_t        peak = r->graph_capacity;
	assert(s->desc.work_count == 2 && s->arrays[0]->id == 1 && !s->arrays[1] && s->arrays[2]->id == 3);
	assert(s->desc.work[reuse].kind == VRX_WORK_RENDER && s->desc.work[!reuse].kind == VRX_WORK_COPY);
	const vrx_render_input_t *render = &s->payloads[reuse].render;
	assert(render->group.draw_count == 1 && render->first == render->last && render->first->packet->group == reuse);
	assert(s->payloads[!reuse].copy.destination.buffer.id == dst.id);
	const vrx_operation_t *ops = b->ring.uploads->operations;
	assert(ops[0].kind == VRX_WORK_COPY && ops[1].kind == VRX_WORK_RENDER && ops[1].render.work == 3);
	const void *end = reuse ? (const void *)(s->operands + 2) : (const void *)(s->desc.work[1].accesses + 2);
	assert(end == (unsigned char *)s + peak);
	assert(vrx_backend_cancel(b));

	/* Reuse the block for incompatible references. A valid work ID
	 * alone cannot authorize a different member of the union. */
	assert(vrx_backend_begin(b));
	if (reuse) {
		assert(vrx_frame_begin_plan(&f, b->resources, &b->ring, plan, 0, target));
		assert(vrx_plan_dispatch(vrx_frame_encoder(&f, 0), 3, (vrx_dispatch_t){.pipeline.id = 1, .groups = {1, 1, 1}}));
	} else {
		assert(vrx_frame_begin_graph(&f, b->resources, &b->ring, target));
		e = vrx_frame_encoder(&f, 0);
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 3}));
		assert(vrx_graph_draw_array(vrx_frame_encoder(&f, 1), &(vrx_graph_array_t){.id = 1, .vertices = 1}));
	}
	e = vrx_frame_encoder(&f, 0);
	v = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
	assert(v && vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){dst, 0, 24}, VRX_PRODUCED));
	memset(v, 0, 24);
	for (unsigned attempt = 0; attempt < 2; ++attempt) {
		assert(!vrx_frame_compile(&f, &list, mode, NULL) && !list.head && b->ring.uploads->state == VRX_SEALED);
		assert(strstr(vrx_logical_error(), reuse ? "unknown or duplicate plan dispatch [work #3]" : "missing render group [work #1]"));
		assert(r->joined == s && r->graph_capacity == peak && b->ring.mapped_base);
	}
	assert(vrx_backend_cancel(b));
	assert(vrx_buffer_release(b->resources, dst));

	/* Only the header and alignment padding are active on an empty join. */
	memset(s, 0xa5, peak);
	assert(vrx_backend_begin(b) && vrx_frame_begin_graph(&f, b->resources, &b->ring, target));
	assert(vrx_frame_compile(&f, &list, mode, NULL) && !list.head);
	assert(r->joined == s && r->graph_capacity == peak && !s->desc.work_count && !s->desc.version_count);
	for (size_t i = offsetof(empty_join_t, payloads); i < peak; ++i)
		assert(((unsigned char *)s)[i] == 0xa5);
	assert(vrx_backend_cancel(b));
	if (plan)
		vrx_plan_release(plan);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&f);
}

static void limits(void)
{
	uint32_t           capacity = 0;
	vrx_array_result_t a        = vrx_array_reserve(NULL, &capacity, 0, 0, sizeof(uint32_t));
	assert(!a.error && !a.data && !capacity);
	a = vrx_array_reserve(NULL, &capacity, 2, 1, sizeof(uint32_t));
	assert(!a.error && capacity == 3);
	uint32_t *p     = a.data;
	p[2]            = 123;
	unsigned before = calls;
	for (size_t n = 0; n <= 3; n++) {
		a = vrx_array_reserve(p, &capacity, n, 0, sizeof(*p));
		assert(!a.error && a.data == p && capacity == 3);
	}
	assert(vrx_array_reserve(p, &capacity, SIZE_MAX, 1, 1).error == VRX_ARRAY_OVERFLOW);
	assert(vrx_array_reserve(p, &capacity, UINT32_MAX, 1, 1).error == VRX_ARRAY_OVERFLOW);
#if SIZE_MAX > UINT32_MAX
	assert(vrx_array_reserve(p, &capacity, (size_t)UINT32_MAX + 1, 0, 1).error == VRX_ARRAY_OVERFLOW);
#endif
	assert(vrx_array_reserve(p, &capacity, 4, 0, SIZE_MAX / 4 + 1).error == VRX_ARRAY_OVERFLOW);
	size_t full = SIZE_MAX / 2 + 1;
	assert(vrx_array_grow(p, &full, full, 8, 1).error == VRX_ARRAY_OVERFLOW && full == SIZE_MAX / 2 + 1);
	full = SIZE_MAX;
	assert(vrx_array_grow(p, &full, full, 8, 1).error == VRX_ARRAY_OVERFLOW && full == SIZE_MAX);
	full = 0;
	assert(vrx_array_grow(NULL, &full, 0, 8, SIZE_MAX / 8 + 1).error == VRX_ARRAY_OVERFLOW && !full);
	/* Work arrays must preserve their capacity on either size overflow. */
	full = 0;
	assert(!work_grow(NULL, &full, SIZE_MAX / 16 + 1, 16) && !full);
	full = SIZE_MAX / sizeof(work_arc) / 2 + 1;
	assert(!work_grow(p, &full, sizeof(work_arc), 16) && full == SIZE_MAX / sizeof(work_arc) / 2 + 1);
	assert(calls == before && capacity == 3 && p[2] == 123);
	free(p);

	/* A failed gather must preserve the count described by the old
	 * offsets, both on arithmetic failure and on a failed allocation. */
	vrx_schedule_t      s     = {0};
	vrx_recording_t     r     = {.group_count = 1};
	vrx_compile_stats_t stats = {0};
	assert(vrx_schedule_gather(&s, &r, &stats));
	vrx_schedule_partition(&s);
	uint32_t *offsets = s.offsets;
	before            = calls;
	r.group_count     = UINT32_MAX;
	assert(!vrx_schedule_gather(&s, &r, &stats) && calls == before);
	assert(s.phase_count == 1 && s.offsets == offsets && s.phase_capacity == 2);
	r.group_count = 2;
	reject        = offsets;
	assert(!vrx_schedule_gather(&s, &r, &stats) && !reject);
	assert(s.phase_count == 1 && s.offsets == offsets && s.phase_capacity == 2 && !offsets[1]);
	assert(vrx_schedule_gather(&s, &r, &stats) && s.phase_count == 2 && s.phase_capacity == 3);
	vrx_schedule_free(&s);
}

/* A byte-count proof belongs to one worker. Include both larger formats
 * between direct draws and check that the next worker can use a fixed
 * stride again, even after reusing the schedule. */
static void packet_strides(void)
{
	typedef struct {
		vrx_packet_t         header;
		vrx_indexed_packet_t payload;
	} Indexed;
	struct {
		Indexed              first, indirect;
		vrx_argument_input_t args;
		vrx_packet_t         array;
		vrx_gcmd_array_t     vertices;
		Indexed              last;
	} mixed                   = {.first.header.sequence = 1,
	                  .indirect.header                  = {.sequence = 2, .flags = VRX_PACKET_INDIRECT},
	                  .array                            = {.sequence = 3, .tag = VRX_ARRAY},
	                  .last.header.sequence             = 4};
	Indexed         direct[]  = {{.header.sequence = 5}, {.header.sequence = 6}};
	vrx_worker_t    workers[] = {{.arena = (uint8_t *)&mixed, .bytes = sizeof mixed, .count = 4},
	   {.arena = (uint8_t *)direct, .bytes = sizeof direct, .count = 2}};
	vrx_recording_t r         = {.group_count = 1, .limits.workers = 2, .workers = workers};
	vrx_schedule_t  s         = {0};
	assert(!vrx_worker_direct_indexed(workers) && vrx_worker_direct_indexed(workers + 1));
	for (unsigned i = 0; i < 2; ++i) {
		vrx_compile_stats_t stats = {0};
		assert(vrx_schedule_gather(&s, &r, &stats));
		assert(s.count == 6 && !s.has_boundaries && stats.t1_bytes == sizeof mixed + sizeof direct);
		for (unsigned j = 0; j < 6; ++j)
			assert(s.entries[j].packet->sequence == 1 + (j + i * 4) % 6);
		vrx_worker_t swap = workers[0];
		workers[0]        = workers[1];
		workers[1]        = swap;
	}
	vrx_schedule_free(&s);
}

static void links(void)
{
	work_graph g = {0};
	assert(work_graph_init(&g, 2, false));
	unsigned before = calls;
	for (unsigned i = 0; i < 33; ++i) {
		if (i == 16) {
			work_arc *old = g.arcs;
			reject        = old;
			assert(!work_graph_link(&g, 0, 1, VRX_DEP_ORDER) && !reject);
			assert(g.arcs == old && g.arc_capacity == 16 && g.arc_count == 16);
			assert(g.nodes[0].outgoing == 16 && g.nodes[1].incoming == 16);
		}
		assert(work_graph_link(&g, 0, 1, VRX_DEP_ORDER));
		assert(g.arc_capacity == (16u << (i / 16)));
	}
	assert(calls == before + 4 && g.arc_count == 33);
	for (size_t i = 0; i < g.arc_count; ++i)
		assert(g.arcs[i].incoming == i && g.arcs[i].outgoing == i && g.arcs[i].reasons == VRX_DEP_ORDER);
	work_graph_undo(&g, 16);
	assert(g.nodes[0].outgoing == 16 && g.nodes[1].incoming == 16);
	work_graph_undo(&g, 0);
	assert(!g.nodes[0].outgoing && !g.nodes[1].incoming);
	work_graph_release(&g);
}

/* Fifteen parallel predecessors of a dead intermediate. The first
 * bridge must grow the array while walking incoming links. */
static void bridges(bool fail)
{
	work_graph state = {0}, *g = &state;
	assert(work_graph_init(g, 3, true));
	vrx_work_t       ops[]    = {{.id = 3}, {.id = 2}, {.id = 1}};
	vrx_work_group_t groups[] = {{.work = ops}, {.work = ops + 1}, {.work = ops + 2}};
	for (unsigned i = 0; i < 15; ++i)
		assert(work_graph_link(g, 0, 1, VRX_DEP_ORDER));
	assert(work_graph_link(g, 1, 2, VRX_DEP_ORDER));
	assert(work_graph_order(g, groups, false));
	work_graph_save(g);
	work_graph_seed(g, 0);
	work_graph_seed(g, 2);
	work_graph_live(g, VRX_DEP_RAW);
	if (fail) {
		reject = g->arcs;
		assert(!work_graph_bridge(g, VRX_DEP_ORDER) && !reject);
		assert(g->arc_count == 16 && g->arc_capacity == 16);
	} else {
		assert(work_graph_bridge(g, VRX_DEP_ORDER));
		assert(g->arc_count == 31 && g->live_count == 2);
		assert(work_graph_reaches(g, 0, 2) && !work_graph_reaches(g, 2, 0));
		size_t trial = g->arc_count;
		assert(work_graph_link(g, 2, 0, VRX_DEP_WAW));
		assert(!work_graph_order(g, groups, true));
		const work_arc *a = work_graph_cycle(g);
		assert(a->before == 0 && a->after == 2 && a->reasons == VRX_DEP_ORDER);
		work_graph_undo(g, trial);
		assert(work_graph_order(g, groups, true));
		assert(g->order[0] == 0 && g->order[1] == 2);
		work_graph_restore(g);
		assert(g->arc_count == 16 && !g->live_count);
		for (unsigned i = 0; i < 3; ++i)
			assert(g->order[i] == i && !g->nodes[i].live && !g->nodes[i].seen);
		assert(g->nodes[0].outgoing == 15 && g->nodes[2].incoming == 16);
	}
	work_graph_release(g);
}

/* Exercise the same growth failure through Work's renderer rules. */
static void bridge_failure(void)
{
	vrx_work_t ops[] = {
	{.id = 3, .kind = VRX_WORK_COMPUTE, .observable = true},
	{.id = 2, .kind = VRX_WORK_COMPUTE},
	{.id = 1, .kind = VRX_WORK_COMPUTE, .observable = true}};
	vrx_edge_t edges[16];
	for (unsigned i = 0; i < 15; ++i)
		edges[i] = (vrx_edge_t){3, 2};
	edges[15]               = (vrx_edge_t){2, 1};
	vrx_logical_desc_t desc = {.work = ops, .work_count = 3, .edges = edges, .edge_count = 16};
	vrx_logical_t     *l    = vrx_logical_build(&desc);
	assert(l);
	reject_bridge = true;
	assert(!vrx_graph_build(l) && !reject_bridge);
	assert(!strcmp(vrx_logical_error(), "graph allocation failed"));
	vrx_graph_t *result = vrx_graph_build(l);
	assert(result && result->live_count == 2 && result->dependency_count == 1);
	assert(result->dependencies[0].before == 3 && result->dependencies[0].after == 1);
	vrx_graph_free(result);
	vrx_logical_free(l);
}

static void bindings(vrx_backend_t *b)
{
	/* Culled declarations still have bindings, with no native allocations. */
	vrx_transient_use_t   uses[]   = {{.storage.slot = 1, .bytes = 64}, {.storage.slot = 2, .bytes = 32}};
	vrx_plan_schedule_t   s        = {.transients = uses, .transient_count = 1};
	vrx_transient_t       sizes[2] = {0};
	vrx_transient_stats_t stats    = {0};
	assert(vrx_backend_begin(b));
	uint32_t               slot = b->ring.frame_index;
	vrx_transient_frame_t *f    = vrx_registry_transients(b->resources, slot);
	assert(vrx_transient_bind(b->resources, slot, b->ring.generation, &s, sizes, &stats));
	vrx_transient_binding_t *old = f->bindings;
	reject                       = old;
	s.transient_count            = 2;
	assert(!vrx_transient_bind(b->resources, slot, b->ring.generation, &s, sizes, &stats) && !reject);
	assert(f->bindings == old && f->count == 1 && f->capacity == 1 && old->buffer.bytes == 64);
	assert(vrx_transient_bind(b->resources, slot, b->ring.generation, &s, sizes, &stats));
	assert(f->count == 2 && f->capacity == 2 && f->bindings[1].buffer.bytes == 32);
	assert(vrx_backend_cancel(b));
}

static void snapshots(vrx_backend_t *b, vrx_compile_mode_t mode)
{
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 8, 1024}));
	vrx_t2cmd_list_t   list   = {0};
	vrx_texture_view_t target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_upload_plan_t *p      = b->ring.uploads;
	unsigned           first  = p->model_capacity + 1;
	for (unsigned n = first; n <= first + 1; ++n) {
		assert(vrx_backend_begin(b) && vrx_frame_begin_graph(&frame, b->resources, &b->ring, target));
		vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
		void         *v = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
		void         *i = vrx_graph_alloc(e, 2, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
		void         *m = vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}});
		assert(v && i && m);
		memset(v, 0, 24);
		memset(i, 0, 6);
		memset(m, 0, 64);
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 5, .color.output = 4}));
		assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 4));
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 5, .bindings.slots.pipeline = 1, .mesh = {1, 2}, .instances = 3}));
		for (unsigned j = 1; j <= n; ++j)
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 5, .bindings.sequence = j, .vertices = 1, .model = {n, j}}));

		if (n > first) {
			/* The table suffix and both earlier snapshots have grown by
			 * the time the model reservation fails. Only capacity survives. */
			float(*old)[16]             = p->models;
			reject                      = old;
			vrx_frame_usage_t producers = p->used;
			assert(!vrx_frame_compile(&frame, &list, mode, NULL) && !reject);
			assert(p->models == old && p->model_capacity == first && old[0][0] == first);
			assert(p->selection_capacity == n + 1 && p->draw_capacity == n + 1);
			assert(b->ring.mapped_base && p->state == VRX_SEALED && !list.head && !list.ring);
			assert(!p->operation_count && !p->draw_count && !p->model_count && !p->selection_count && !p->table_count && !p->table_bytes);
			assert(!memcmp(&p->used, &producers, sizeof(producers)));
			assert(!vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 5, .vertices = 1}));
		}
		assert(vrx_frame_compile(&frame, &list, mode, NULL));
		assert(p->state == VRX_FROZEN && p->draw_count == n + 1 && p->model_count == n && p->model_capacity == n);
		assert(p->table_count == 1 && p->selection_count == 1 && p->models[n - 1][1] == n);
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(b, &list, &checked));
		assert(vrx_backend_cancel(b));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
}

void test_arrays(vrx_backend_t *b)
{
	layout();
	group_limit(b);
	plan_limits(b);
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		join_retry(b, false, mode);
		join_retry(b, true, mode);
	}
	limits();
	packet_strides();
	links();
	bridges(true);
	bridges(false);
	bridge_failure();
	bindings(b);
	snapshots(b, VRX_COMPILE_OPTIMIZED);
	snapshots(b, VRX_COMPILE_REFERENCE);
}
