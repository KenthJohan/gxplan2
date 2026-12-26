#include "../src/core/array.h"
#include "../src/backend/internal.h"
#include "../src/compiler/plan.h"
#include "../src/graph/internal.h"
#include "../src/resources/transient.h"
#include <assert.h>
#include <string.h>

/* Fail the named live allocation once, independently of other resizes. */
static void    *reject;
static unsigned calls;
void           *__real_realloc(void *, size_t);
void           *__wrap_realloc(void *old, size_t bytes)
{
	++calls;
	assert(bytes);
	if (reject && old == reject) {
		reject = NULL;
		return NULL;
	}
	return __real_realloc(old, bytes);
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

static void links(void)
{
	vrx_node_t     nodes[2] = {0};
	vrx_analysis_t g        = {.nodes = nodes};
	unsigned       before   = calls;
	for (unsigned i = 0; i < 33; ++i) {
		if (i == 16) {
			vrx_arc_t *old = g.arcs;
			reject         = old;
			assert(!vrx_graph_link(&g, 0, 1, VRX_DEP_ORDER) && !reject);
			assert(strstr(vrx_logical_error(), "graph allocation failed"));
			assert(g.arcs == old && g.capacity == 16 && g.count == 16);
			assert(nodes[0].outgoing == 16 && nodes[1].incoming == 16);
		}
		assert(vrx_graph_link(&g, 0, 1, VRX_DEP_ORDER));
		assert(g.capacity == (16u << (i / 16)));
	}
	assert(calls == before + 4 && g.count == 33);
	for (size_t i = 0; i < g.count; ++i)
		assert(g.arcs[i].incoming == i && g.arcs[i].outgoing == i && g.arcs[i].reason == VRX_DEP_ORDER);
	free(g.arcs);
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
			assert(!vrx_frame_compile(&frame, &list, mode) && !reject);
			assert(p->models == old && p->model_capacity == first && old[0][0] == first);
			assert(p->selection_capacity == n + 1 && p->draw_capacity == n + 1);
			assert(b->ring.mapped_base && p->state == VRX_SEALED && !list.head && !list.ring);
			assert(!p->operation_count && !p->draw_count && !p->model_count && !p->selection_count && !p->table_count && !p->table_bytes);
			assert(!memcmp(&p->used, &producers, sizeof(producers)));
			assert(!vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 5, .vertices = 1}));
		}
		assert(vrx_frame_compile(&frame, &list, mode));
		assert(p->state == VRX_FROZEN && p->draw_count == n + 1 && p->model_count == n && p->model_capacity == n);
		assert(p->table_count == 1 && p->selection_count == 1 && p->models[n - 1][1] == n);
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(b, &list, &checked));
		assert(vrx_backend_cancel(b));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
}

void test_arrays(vrx_backend_t *b)
{
	limits();
	links();
	bindings(b);
	snapshots(b, VRX_COMPILE_OPTIMIZED);
	snapshots(b, VRX_COMPILE_REFERENCE);
}
