/* Combine ../graph.c's reuse and combined-reasons tests with executable
 * copies. Two writers share a word. Read each into a separate export.
 * A dead reader can bridge explicit order, never data order alone. */
#include "observations.h"
#include "lifetimes.h"
#include "../../src/recording/graph.h"

enum { SEED = 1,
	P,
	Q,
	LEFT,
	RIGHT,
	UNUSED };
enum { SAVE_Q = 1,
	PUT_Q,
	SAVE_P,
	PUT_P,
	DEAD };
static const vrx_graph_copy_t copies[] = {
{.id = PUT_P, .source = SEED, .destination = P, .read = {0, 4}},
{.id = SAVE_P, .source = P, .destination = LEFT},
{.id = PUT_Q, .source = SEED, .destination = Q, .read = {4, 4}},
{.id = SAVE_Q, .source = Q, .destination = RIGHT},
{.id = DEAD, .source = P, .destination = UNUSED}};

typedef struct {
	const char *name;
	bool        roots;
	int         edges;
	vrx_edge_t  edge[2];
	RefVerdict  verdict;
	const char *reject;
} Writers;

static const Writers cases[] = {
{"bridge", true, 2, {{PUT_P, DEAD}, {DEAD, PUT_Q}}, REF_OK, NULL},
{"reverse", true, 1, {{PUT_Q, PUT_P}}, REF_OK, NULL},
{"ambiguous", true, 1, {{DEAD, PUT_Q}}, REF_OK, "ambiguous writes"},
{"clobber", true, 2, {{PUT_P, PUT_Q}, {PUT_Q, SAVE_P}}, REF_UNSAFE, "cycle"},
{"dead-cycle", false, 1, {{DEAD, PUT_P}}, REF_INVALID, "cycle"},
{.name = "empty", .verdict = REF_OK}};

static void enumerate(const Writers *w, RefAnswers *answers)
{
	Invocation  inv = {.profile = {.capacity = REF_TOTAL, .binding_supported = true}};
	RefProgram *p   = &inv.program;
	for (int v = SEED; v <= UNUSED; ++v) {
		p->version[p->nversions++]        = (RefVersion){.name = v, .extent = v == SEED ? 2 : 1, .imported = v == SEED, .entry = {9, 9}};
		inv.binding.cell[v][0].allocation = v == Q ? P : v;
	}
	inv.binding.cell[SEED][1] = (RefLocation){SEED, 4};
	for (unsigned i = 0; i < REF_OPS; ++i) {
		vrx_graph_copy_t c = copies[i];
		/* No pair has consecutive source AND destination ranges. */
		RefOperation *op   = &p->op[p->nops++];
		op->batch_class    = c.id;
		op->step           = (RefStep){.name = c.id, .function = REF_ADD, .nrecords = 1, .nwrites = 1};
		op->step.record[0] = (RefRecord){.nreads = 1, .read = {{c.source, 1u << (c.read.offset / 4)}}};
		op->step.write[0]  = (RefWrite){c.destination, 1, 1};
	}
	for (int i = 0; i < w->edges; ++i)
		p->pair[p->npairs++] = (RefPair){w->edge[i].before, w->edge[i].after};
	if (w->roots)
		for (int v = LEFT; v <= RIGHT; ++v)
			p->output[p->noutputs++] = (RefOutput){v, {v, 1}};
	ref_enumerate(p, &inv.binding, &inv.profile, answers);
	CHECK(answers->verdict == w->verdict);
	int calls = w->roots ? 4 : 0;
	CHECK(answers->minimum == (w->verdict == REF_OK ? calls : -1));
	if (w->verdict == REF_OK)
		CHECK(answers->safe == (w->reject ? 2 : 1));
}

/* The device exposes five physical buffers. Neither the order nor the
 * writer of the shared word can be deduced from its final contents. */
typedef struct {
	vrx_buffer_handle_t seed, shared, left, right, unused;
} Buffers;

typedef struct {
	RefCell shared, left, right, unused;
} Memory;

static void execute(Expansion *a, Memory *m, Buffers b, vrx_buffer_slice_t src, vrx_buffer_slice_t dst,
const vrx_work_group_t *group)
{
	CHECK(src.byte_size == 4 && dst.byte_size == 4 && !dst.byte_offset);
	RefCell source, *target;
	int     id, version;
	if (dst.buffer.id == b.shared.id) {
		CHECK(src.buffer.id == b.seed.id && (src.byte_offset == 0 || src.byte_offset == 4));
		source  = (RefCell){SEED, src.byte_offset / 4, 0, 9};
		target  = &m->shared;
		id      = src.byte_offset ? PUT_Q : PUT_P;
		version = src.byte_offset ? Q : P;
	} else {
		CHECK(src.buffer.id == b.shared.id && !src.byte_offset);
		source = m->shared;
		if (dst.buffer.id == b.left.id) {
			target  = &m->left;
			id      = SAVE_P;
			version = LEFT;
		} else if (dst.buffer.id == b.right.id) {
			target  = &m->right;
			id      = SAVE_Q;
			version = RIGHT;
		} else {
			CHECK(dst.buffer.id == b.unused.id);
			target  = &m->unused;
			id      = DEAD;
			version = UNUSED;
		}
	}
	/* Named selections survive in public graph accesses. Check these
	 * independently against the physical execution at that step. */
	int requested = source.version;
	if (group) {
		CHECK(group->work->id == (unsigned)id && group->accesses[1].version == (unsigned)version);
		requested = group->accesses[0].version;
	}
	CHECK(a->trace.nsteps < REF_OPS);
	RefExecution *run             = &a->trace.run[a->trace.nsteps++];
	run->step                     = (RefStep){.name = id, .function = REF_ADD, .nrecords = 1, .nwrites = 1};
	run->step.record[0]           = (RefRecord){.nreads = 1, .read = {{requested, 1u << source.index}}};
	run->step.write[0]            = (RefWrite){version, 1, 1};
	run->read[0][0][source.index] = source;
	*target                       = (RefCell){version, 0, id, source.value};
	run->result[0][0]             = target->value;
	++a->records;
}

static void outputs(Expansion *a, const Memory *m, const vrx_logical_desc_t *joined)
{
	CHECK(joined->root_count <= REF_OUTPUTS);
	for (unsigned i = 0; i < joined->root_count; ++i) {
		vrx_root_t root = joined->roots[i];
		CHECK(root.kind == VRX_ROOT_EXPORT && (root.version == LEFT || root.version == RIGHT));
		RefExit *out = &a->trace.output[a->trace.noutputs++];
		out->request = (RefOutput){root.version, {root.version, 1}};
		out->cell[0] = root.version == LEFT ? m->left : m->right;
	}
}

static void schedule(Expansion *a, const vrx_graph_t *graph, const vrx_logical_desc_t *joined, Buffers b)
{
	Memory memory = {0};
	for (unsigned i = 0; i < graph->live_count; ++i) {
		const vrx_work_group_t *g = graph->schedule[i];
		CHECK(g->work->kind == VRX_WORK_COPY && g->access_count == 2);
		const vrx_access_t *use = g->accesses;
		CHECK(use[0].intent == VRX_READ && use[1].intent == VRX_WRITE);
		execute(a, &memory, b, use[0].range.buffer, use[1].range.buffer, g);
	}
	outputs(a, &memory, joined);
}

/* Swap just the requested name on an actual scheduled read. The address,
 * installed tag, read value, output bytes, order and all cuts stay fixed. */
static void wrong_version(const vrx_graph_t *graph, const vrx_logical_desc_t *joined, Buffers b, const RefAnswers *answers, unsigned cuts)
{
	const vrx_work_group_t *groups[REF_OPS];
	CHECK(graph->live_count == 4);
	memcpy(groups, graph->schedule, graph->live_count * sizeof(*groups));
	vrx_work_group_t reader = *groups[1];
	vrx_access_t     use[]  = {reader.accesses[0], reader.accesses[1]};
	CHECK(use[0].version == P || use[0].version == Q);
	use[0].version    = use[0].version == P ? Q : P;
	reader.accesses   = use;
	groups[1]         = &reader;
	vrx_graph_t bad   = *graph;
	bad.schedule      = groups;
	Expansion changed = {.cuts = cuts};
	schedule(&changed, &bad, joined, b);
	reject_fault(answers, &changed, REF_WRONG_TRACE);
}

static void inspect(const vrx_graph_t *graph, const vrx_logical_desc_t *joined, Buffers b, const RefAnswers *answers, unsigned cuts)
{
	/* The inspection API exposes logical steps only. Check the
	 * partition actually emitted by this compile. */
	Expansion a = {.cuts = cuts};
	schedule(&a, graph, joined, b);
	CHECK(ref_check(answers, &a.trace, a.cuts) == REF_OK);
	/* VRX reports inclusive whole steps. The oracle separates the
	 * read and write instants, including entry zero and terminal exit. */
	for (int i = 0; i < answers->logical; ++i) {
		const RefOrder *o = &answers->order[i];
		int             j = 0;
		while (j < a.trace.nsteps && o->trace.run[j].step.name == a.trace.run[j].step.name)
			++j;
		if (j != a.trace.nsteps)
			continue;
		for (int v = SEED; v <= UNUSED; ++v)
			for (int c = 0; c < (v == SEED ? 2 : 1); ++c) {
				RefLifetime life = o->life[v][c];
				check_bytes(graph, v, 4 * c, 4, life.begin / 2, (life.end + 1) / 2);
			}
		return;
	}
	CHECK(false);
}

static void replay(Expansion *a, const vrx_t2cmd_list_t *list, const vrx_logical_desc_t *joined, Buffers b)
{
	Memory memory  = {0};
	bool   copying = false;
	for (size_t at = 0; at < list->head;) {
		uint32_t       op;
		const uint8_t *data = list->buffer + at;
		at += command_size(list, at, &op);
		if (op == VRX_T2OP_BEGIN_COPY_PASS) {
			CHECK(!copying);
			copying = true;
		} else if (op == VRX_T2OP_END_COPY_PASS) {
			CHECK(copying);
			copying = false;
		} else {
			CHECK(copying && op == VRX_T2OP_COPY_BUFFER);
			vrx_t2cmd_copy_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			cut(a);
			execute(a, &memory, b, (vrx_buffer_slice_t){cmd.source, cmd.source_offset, cmd.destination.byte_size},
			cmd.destination, NULL);
		}
	}
	CHECK(!copying);
	outputs(a, &memory, joined);
}

static void run(const Writers *w, Layout layout, vrx_compile_mode_t mode, const RefAnswers *answers)
{
	describe(w->name, GRAPH, layout, mode);
	vrx_backend_t b;
	test_backend_init(&b, ARENA);
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){3, REF_OPS, 1024}));
	Buffers buffers = {test_buffer(&b, VRX_BUFFER_VERTEX, 8), test_buffer(&b, VRX_BUFFER_VERTEX, 4),
	test_buffer(&b, VRX_BUFFER_VERTEX, 4), test_buffer(&b, VRX_BUFFER_VERTEX, 4), test_buffer(&b, VRX_BUFFER_VERTEX, 4)};
	CHECK(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.ring, (vrx_texture_view_t){0}));
	vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
	for (unsigned i = REF_OPS; i-- > 0;)
		CHECK(vrx_graph_copy(worker(&frame, layout, i, REF_OPS), &copies[i]));
	for (int i = 0; i < w->edges; ++i)
		CHECK(vrx_graph_edge(e, w->edge[i].before, w->edge[i].after));
	if (w->roots)
		CHECK(vrx_graph_root(e, VRX_ROOT_EXPORT, LEFT) && vrx_graph_root(e, VRX_ROOT_EXPORT, RIGHT));
	vrx_buffer_handle_t handles[] = {{0}, buffers.seed, buffers.shared, buffers.shared, buffers.left, buffers.right, buffers.unused};
	for (int v = SEED; v <= UNUSED; ++v)
		CHECK(vrx_graph_buffer(e, v, (vrx_buffer_slice_t){handles[v], 0, v == SEED ? 8 : 4},
		v == SEED ? VRX_IMPORTED_INITIALIZED : VRX_PRODUCED));
	vrx_t2cmd_list_t list     = {0};
	bool             compiled = vrx_frame_compile(&frame, &list, mode);
	CHECK(compiled == !w->reject);
	if (!compiled)
		CHECK(!list.head && strstr(vrx_logical_error(), w->reject));

	vrx_logical_t *logical = vrx_expand_recording(frame.recording->joined);
	CHECK(logical);
	vrx_graph_t *graph = vrx_graph_build(logical);
	if (w->reject) {
		CHECK(!graph && strstr(vrx_logical_error(), w->reject));
		report(answers, NULL);
	} else {
		CHECK(graph);
		Expansion actual = {0};
		replay(&actual, &list, logical->desc, buffers);
		report(answers, &actual);
		inspect(graph, logical->desc, buffers, answers, actual.cuts);
		if (graph->live_count)
			wrong_version(graph, logical->desc, buffers, answers, actual.cuts);
	}
	vrx_graph_free(graph);
	vrx_logical_free(logical);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	CHECK(vrx_backend_cancel(&b));
	CHECK(vrx_backend_fini(&b));
}

void test_graph(void)
{
	static RefAnswers answers;
	for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
		describe(cases[i].name, GRAPH, CONTIGUOUS, VRX_COMPILE_OPTIMIZED);
		enumerate(&cases[i], &answers);
		for (int layout = 0; layout < LAYOUTS; ++layout)
			for (int mode = VRX_COMPILE_OPTIMIZED; mode <= VRX_COMPILE_REFERENCE; ++mode)
				run(&cases[i], layout, mode, &answers);
	}
}
