/* Indexed versions of the ordering, interval and state-run controls in
 * ../compiler.c. Feed exactly the same selections to explicit and graph
 * recording. No VRX ordering or compatibility code builds the oracle. */
#include "observations.h"
#include "plan_inputs.h"
#include "../../src/recording/graph.h"

typedef struct {
	unsigned sequence, slot, count, mesh, pipeline, material, depth, flags;
	bool     indivisible;
} Draw;

typedef enum {
	UI,
	RELAXED,
	TIES,
	OWNERS,
	SPLIT,
	FIXED,
	EFFECTS,
	BOUNDARY,
	MOVING_CUT,
	INNER_JOIN,
	OVERWRITE,
	EQUAL_WRITE,
	EARLY,
	TOO_LARGE,
	DUPLICATE,
	INTERIOR,
	MIXED_EFFECT,
	REPEATED,
	MEMBER_SPLIT,
	GAPS
} Scenario;

typedef struct {
	const char       *name;
	vrx_phase_order_t order;
	int               minimum;
	Scenario          scenario;
	unsigned          n;
	const Draw       *draw;
} Case;

static const Draw meshes[] = {
{.sequence = 1, .slot = 0, .count = 1},
{.sequence = 2, .slot = 1, .count = 1, .mesh = 1},
{.sequence = 3, .slot = 4, .count = 1}};

/* Same depths and materials as shuffled() in ../compiler.c. */
static const Draw depths[] = {
{.sequence = 1, .slot = 0, .count = 1, .pipeline = 1, .material = 7, .depth = 42},
{.sequence = 2, .slot = 1, .count = 1, .pipeline = 1, .material = 7},
{.sequence = 3, .slot = 2, .count = 1, .material = 9, .depth = UINT32_MAX},
{.sequence = 4, .slot = 3, .count = 1, .pipeline = 1, .material = 6, .depth = 42}};

static const Draw boundary[] = {
{.sequence = 1, .slot = 1, .count = 1},
{.sequence = 2, .slot = 1, .count = 1, .flags = VRX_BOUNDARY_BEFORE}};

static const Draw readers[] = {
{.sequence = 2, .slot = 1, .count = 1},
{.sequence = 3, .slot = 1, .count = 1}};

static const Case cases[] = {
#ifdef VRX_TEST_GROUPING
{"repeat-merge", VRX_PHASE_STRICT, 2, REPEATED, 4, (const Draw[]){{.sequence = 1, .count = 1}, {.sequence = 2, .count = 1}, {.sequence = 3, .count = 1}, {.sequence = 4, .count = 1}}},
{"member-split", VRX_PHASE_STRICT, 2, MEMBER_SPLIT, 2, (const Draw[]){{.sequence = 1, .count = 1}, {.sequence = 2, .slot = 1, .count = 3}}},
{"gaps", VRX_PHASE_STRICT, 1, GAPS, 2, (const Draw[]){{.sequence = 1, .count = 1}, {.sequence = 2, .slot = 3, .count = 1}}},
{"opaque-aba", VRX_PHASE_OPAQUE, 3, UI, 3, meshes},
{"same-owner-aba", VRX_PHASE_UNORDERED, 2, RELAXED, 3, (const Draw[]){{.sequence = 1, .count = 1}, {.sequence = 2, .slot = 1, .mesh = 1, .count = 1}, {.sequence = 3, .slot = 2, .count = 1}}},
#endif
{"strict-ui", VRX_PHASE_STRICT, 3, UI, 3, meshes},
{"unordered", VRX_PHASE_UNORDERED, 2, RELAXED, 3, meshes},
{"front-ties", VRX_PHASE_FRONT_TO_BACK, 3, TIES, 4, depths},
{"alpha-ties", VRX_PHASE_BACK_TO_FRONT, 4, TIES, 4, depths},
{"opaque", VRX_PHASE_OPAQUE, 3, TIES, 4, depths},
{"owners", VRX_PHASE_UNORDERED, 1, OWNERS, 2, (const Draw[]){{.sequence = 1, .slot = 0, .count = 1}, {.sequence = 2, .slot = 4, .count = 1}}},
{"split", VRX_PHASE_STRICT, 2, SPLIT, 2, (const Draw[]){{.sequence = 1, .slot = 4, .count = 1}, {.sequence = 2, .slot = 1, .count = 3}}},
{"indivisible", VRX_PHASE_STRICT, 1, FIXED, 1, (const Draw[]){{.sequence = 1, .slot = 1, .count = 2, .indivisible = true}}},
{"boundary", VRX_PHASE_STRICT, 2, BOUNDARY, 2, boundary},
/* Explicit intervals. The marked second draw moves behind the third.
 * The first two emitted inputs cannot join. The last two can in depth order. */
{"moving-cut", VRX_PHASE_UNORDERED, 3, MOVING_CUT, 3, (const Draw[]){{.sequence = 1, .count = 1}, {.sequence = 2, .slot = 1, .count = 1, .material = 1, .flags = VRX_BOUNDARY_BEFORE}, {.sequence = 3, .slot = 2, .count = 1}}},
{"inner-join", VRX_PHASE_FRONT_TO_BACK, 2, INNER_JOIN, 3, (const Draw[]){{.sequence = 1, .count = 1}, {.sequence = 2, .slot = 1, .count = 1, .depth = 2, .flags = VRX_BOUNDARY_BEFORE}, {.sequence = 3, .slot = 2, .count = 1, .depth = 1}}},
{"effects", VRX_PHASE_UNORDERED, 2, EFFECTS, 2, (const Draw[]){{.sequence = 2, .slot = 0, .count = 1, .pipeline = EFFECT_PIPELINE, .flags = VRX_SIDE_EFFECT}, {.sequence = 3, .slot = 4, .count = 1, .pipeline = EFFECT_PIPELINE, .flags = VRX_SIDE_EFFECT}}},
{"oversized", VRX_PHASE_STRICT, -1, TOO_LARGE, 1, (const Draw[]){{.sequence = 1, .slot = 0, .count = 3, .indivisible = true}}},
{"duplicate", VRX_PHASE_STRICT, -1, DUPLICATE, 2, (const Draw[]){{.sequence = 1, .slot = 1, .count = 1}, {.sequence = 1, .slot = 2, .count = 1}}},
{"overwrite", VRX_PHASE_STRICT, 3, OVERWRITE, 2, readers},
{"equal-write", VRX_PHASE_STRICT, 3, EQUAL_WRITE, 2, readers},
{"early-write", VRX_PHASE_STRICT, -1, EARLY, 2, readers},
{"inner-bound", VRX_PHASE_STRICT, 2, INTERIOR, 2, boundary},
{"mixed-effect", VRX_PHASE_STRICT, 2, MIXED_EFFECT, 2, (const Draw[]){{.sequence = 1, .slot = 1, .count = 1}, {.sequence = 2, .slot = 1, .count = 1, .pipeline = EFFECT_PIPELINE, .flags = VRX_SIDE_EFFECT}}}};

static const unsigned values[2][REF_CELLS] = {{7, 9, 11, 13}, {7, 9, 17, 19}};

static bool replacement(const Case *c)
{
	return c->scenario == OVERWRITE || c->scenario == EQUAL_WRITE || c->scenario == EARLY;
}

static unsigned copy_source(const Case *c)
{
	return c->scenario == OVERWRITE ? 2 : PATCH_CELL;
}

static unsigned group(const Case *c, Path path, Draw d)
{
	if (path == EXPLICIT)
		return 0;
	return replacement(c) || c->scenario == EFFECTS || c->scenario == BOUNDARY ? d.sequence : 10;
}

static int selected(const Case *c, Draw d)
{
	return replacement(c) && d.sequence == 3 ? PATCH : FIRST + d.slot / REF_CELLS;
}

/* Compare pairs directly. Effect positions and interval ends are defined
 * by sequence before depth/state ordering is considered. */
static bool precedes(const Case *c, Draw a, Draw b)
{
	bool     earlier = a.sequence < b.sequence;
	unsigned lo = earlier ? a.sequence : b.sequence, hi = earlier ? b.sequence : a.sequence;
	for (unsigned i = 0; i < c->n; ++i) {
		Draw d = c->draw[i];
		if ((d.flags & VRX_BOUNDARY_BEFORE) && lo < d.sequence && d.sequence <= hi)
			return earlier;
		if ((d.flags & VRX_SIDE_EFFECT) && lo <= d.sequence && d.sequence <= hi)
			return earlier;
	}
	if (c->order == VRX_PHASE_UNORDERED)
		return false;
	if (c->order == VRX_PHASE_OPAQUE) {
		if (a.pipeline != b.pipeline)
			return a.pipeline < b.pipeline;
		if (a.material != b.material)
			return a.material < b.material;
	}
	if (c->order != VRX_PHASE_STRICT && a.depth != b.depth)
		return c->order == VRX_PHASE_BACK_TO_FRONT ? a.depth > b.depth : a.depth < b.depth;
	return earlier;
}

/* Each draw here is live. Pairwise precedence fixes the number of records
 * before each interval, even when both endpoint draws move. The work
 * model's per-operation breaks would move with the originally marked draw.
 * Intersect the reference masks with the VRX cuts before ranking plans. */
static void interval_cuts(const Case *c, RefAnswers *answers)
{
	unsigned required = 0;
	for (unsigned i = 0; i < c->n; ++i) {
		if (!(c->draw[i].flags & VRX_BOUNDARY_BEFORE))
			continue;
		CHECK(!replacement(c)); /* No scheduled copy inside these phases. */
		unsigned records = 0;
		for (unsigned j = 0; j < c->n; ++j)
			if (c->draw[j].sequence < c->draw[i].sequence)
				records += c->draw[j].count;
		if (records)
			required |= 1u << (records - 1);
	}
	if (!required)
		return;
	answers->minimum    = -1;
	answers->partitions = 0;
	for (int i = 0; i < answers->logical; ++i) {
		RefOrder *order   = &answers->order[i];
		order->minimum    = -1;
		order->partitions = 0;
		for (unsigned mask = 0; mask < REF_MASKS; ++mask) {
			if (required & ~mask) {
				order->cuts[mask]    = REF_BAD_CUT;
				order->blocked[mask] = 0;
			}
			if (order->cuts[mask] != REF_OK)
				continue;
			++order->partitions;
			int batches = 1 + __builtin_popcount(mask);
			if (order->minimum < 0 || batches < order->minimum)
				order->minimum = batches;
		}
		answers->partitions += order->partitions;
		if (order->minimum >= 0 && (answers->minimum < 0 || order->minimum < answers->minimum))
			answers->minimum = order->minimum;
	}
	/* A required cut between steps can always split a supported batch. */
	CHECK((answers->verdict == REF_OK) == (answers->partitions > 0));
}

static void enumerate(const Case *c, Path path, RefAnswers *answers)
{
	Invocation  inv            = {.profile = {.capacity = 2, .carry = true, .binding_supported = true}};
	RefProgram *p              = &inv.program;
	p->version[p->nversions++] = (RefVersion){VERTICES, 2, 0, true, {1, 2}};
	p->version[p->nversions++] = (RefVersion){INDICES, 1, 0, true, {3}};
	for (int i = 0; i < 2; ++i) {
		RefVersion *v = &p->version[p->nversions++];
		*v            = (RefVersion){.name = FIRST + i, .extent = REF_CELLS, .imported = true};
		memcpy(v->entry, values[i], sizeof(v->entry));
	}
	for (int i = 0; i < p->nversions; ++i) {
		RefVersion v = p->version[i];
		for (int k = 0; k < v.extent; ++k)
			inv.binding.cell[v.name][k] = v.name < FIRST ? (RefLocation){v.name, k} :
			                                               (RefLocation){FIRST, ((v.name - FIRST) * REF_CELLS + k) * STRIDE};
	}
	p->output[p->noutputs++] = (RefOutput){1, {replacement(c) ? PATCH : FIRST, 15}};
	for (unsigned i = 0; i < c->n; ++i) {
		Draw          d      = c->draw[i];
		bool          effect = d.flags & VRX_SIDE_EFFECT;
		RefOperation *op     = &p->op[p->nops++];
		/* Pack the bounded work ID and preservation bit together.
		 * Only the second boundary group loads its predecessor. */
		bool preserve            = path != EXPLICIT && c->scenario == BOUNDARY && i > 0;
		op->step                 = (RefStep){.name = d.sequence, .function = REF_MAXIMUM, .nrecords = d.count, .parameter = {d.pipeline, d.material, 3, 2 * group(c, path, d) + preserve}};
		op->event[op->nevents++] = (RefEffect){DRAW_EVENT, true};
		if (effect)
			op->event[op->nevents++] = (RefEffect){EFFECT_EVENT, true};
		CHECK(d.pipeline <= EFFECT_PIPELINE && d.material < 16 && d.mesh < 2);
		op->batch_class = (d.pipeline * 16 + d.material) * 2 + d.mesh;
		op->before      = effect || d.indivisible || replacement(c);
		op->after       = effect || d.indivisible;
		if (!effect && !d.indivisible)
			op->splits = (1u << (d.count - 1)) - 1;
		for (unsigned r = 0; r < d.count; ++r) {
			unsigned slot = d.slot + r;
			CHECK(slot / REF_CELLS == d.slot / REF_CELLS);
			op->step.record[r] = (RefRecord){.ordinal = r, .label = 1 + d.slot / REF_CELLS, .local = r, .constant = slot * STRIDE, .nreads = 3, .read = {{VERTICES, 1u << d.mesh}, {INDICES, 1}, {selected(c, d), 1u << (slot % REF_CELLS)}}};
		}
		for (unsigned j = 0; j < c->n; ++j)
			if (i != j && precedes(c, d, c->draw[j]))
				p->pair[p->npairs++] = (RefPair){d.sequence, c->draw[j].sequence};
	}
	if (replacement(c)) {
		p->version[p->nversions++]          = (RefVersion){.name = PATCH, .extent = REF_CELLS, .parent = FIRST};
		inv.binding.cell[PATCH][PATCH_CELL] = inv.binding.cell[FIRST][PATCH_CELL];
		unsigned      bit                   = 1u << PATCH_CELL;
		RefOperation *copy                  = &p->op[p->nops++];
		copy->batch_class                   = -1;
		copy->step                          = (RefStep){.name = PATCH_OP, .function = REF_ADD, .nrecords = 1, .nwrites = 1};
		copy->step.record[0]                = (RefRecord){.nreads = 1, .read = {{SECOND, 1u << copy_source(c)}}};
		copy->step.write[0]                 = (RefWrite){PATCH, bit, bit};
		if (c->scenario == EARLY)
			p->pair[p->npairs++] = (RefPair){PATCH_OP, 2};
	}
	ref_enumerate(p, &inv.binding, &inv.profile, answers);
	interval_cuts(c, answers);
	CHECK(answers->minimum == c->minimum);
	if (c->scenario == MOVING_CUT)
		CHECK(answers->logical == 2 && answers->partitions == 2);
	if (c->scenario == INNER_JOIN)
		CHECK(answers->logical == 1 && answers->partitions == 2);
	if (replacement(c))
		CHECK(answers->logical == (c->scenario == EARLY ? 1 : 2) && answers->safe == (c->scenario == EARLY ? 0 : 1));
}

static void graph_groups(const Case *c, vrx_frame_t *frame, Layout layout)
{
	vrx_encoder_t e        = vrx_frame_encoder(frame, 0);
	bool          multiple = group(c, GRAPH, c->draw[0]) != 10;
	unsigned      n        = multiple ? c->n : 1;
	for (unsigned i = n; i-- > 0;) {
		unsigned           id = group(c, GRAPH, c->draw[i]);
		vrx_graph_render_t g  = {.id = id, .order = c->order, .color.output = 20 + id, .observable = replacement(c) || c->scenario == EFFECTS || c->scenario == MIXED_EFFECT};
		if (i && c->scenario == BOUNDARY) {
			g.color.load  = VRX_LOAD;
			g.color.input = 20 + c->draw[i - 1].sequence;
		}
		CHECK(vrx_graph_render(worker(frame, layout, i, n), &g));
		if (i)
			CHECK(vrx_graph_edge(e, c->draw[i - 1].sequence, id));
		if (!g.observable && i == n - 1)
			CHECK(vrx_graph_root(e, VRX_ROOT_PRESENT, g.color.output));
	}
	if (replacement(c)) {
		CHECK(vrx_graph_replace(e, PATCH, FIRST));
		CHECK(vrx_graph_copy(worker(frame, layout, 2, 3), &(vrx_graph_copy_t){
		                                                  .id = PATCH_OP, .source = SECOND, .destination = PATCH, .read = {copy_source(c) * STRIDE, STRIDE}, .write = {PATCH_CELL * STRIDE, STRIDE}}));
		CHECK(vrx_graph_root(e, VRX_ROOT_EXPORT, PATCH));
		if (c->scenario == EARLY)
			CHECK(vrx_graph_edge(e, PATCH_OP, 2));
	}
}

/* One immutable layout per case, reused by all worker layouts and both
 * compilers. Declare only the selected storage intervals. A whole read of
 * FIRST on both sides of the replacement would change its legal orders. */
static vrx_execution_plan_t *draw_plan(const Case *c)
{
	enum { BYTES = REF_CELLS * STRIDE };
	vrx_version_t versions[PATCH + REF_OPS] = {
	plan_buffer(VERTICES, VERTICES, 2 * TRIANGLE, VRX_IMPORTED_INITIALIZED),
	plan_buffer(INDICES, INDICES, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(FIRST, FIRST, BYTES, VRX_IMPORTED_INITIALIZED),
	plan_buffer(SECOND, SECOND, BYTES, VRX_IMPORTED_INITIALIZED),
	plan_buffer(PATCH, FIRST, BYTES, VRX_PRODUCED)};
	versions[PATCH - 1].previous    = FIRST;
	const vrx_plan_buffer_t rules[] = {
	{VERTICES, {0, 20, 4}, 0}, {INDICES, {0, 2, 2}, 0},
	{FIRST, {1, STRIDE, STRIDE}, 0}, {SECOND, {1, STRIDE, STRIDE}, 0},
	{PATCH, {1, STRIDE, STRIDE}, 0}};
	unsigned           buffers = replacement(c) ? PATCH : SECOND;
	vrx_work_id_t      ids[REF_OPS];
	vrx_work_t         work[REF_OPS];
	vrx_render_group_t render[REF_OPS];
	vrx_attachment_t   color[REF_OPS];
	vrx_access_t       uses[REF_OPS][2 + REF_OPS];
	unsigned           n = 0;
	for (unsigned i = 0; i < c->n; ++i) {
		Draw     d  = c->draw[i];
		unsigned id = group(c, PLAN, d);
		if (!n || ids[n - 1] != id) {
			ids[n]                = id;
			versions[buffers + n] = plan_image(20 + id, 20, VRX_PRODUCED);
			color[n]              = (vrx_attachment_t){.view = versions[buffers + n].extent.texture, .output = 20 + id};
			if (n && c->scenario == BOUNDARY) {
				color[n].load  = VRX_LOAD;
				color[n].input = color[n - 1].output;
			}
			render[n]  = (vrx_render_group_t){.attachments = color + n, .attachment_count = 1};
			uses[n][0] = plan_read(VERTICES, VRX_ACCESS_VERTEX);
			uses[n][1] = plan_read(INDICES, VRX_ACCESS_INDEX);
			work[n]    = (vrx_work_t){.id = id, .render = render + n, .accesses = uses[n], .access_count = 2, .observable = replacement(c) || c->scenario == EFFECTS || c->scenario == MIXED_EFFECT};
			++n;
		}
		vrx_access_t a                          = plan_read(selected(c, d), VRX_ACCESS_STORAGE);
		a.range                                 = plan_range((d.slot % REF_CELLS) * STRIDE, d.count * STRIDE);
		uses[n - 1][work[n - 1].access_count++] = a;
	}
	vrx_logical_phase_t phase      = {1, c->order, ids, n};
	vrx_logical_pass_t  pass       = {1, &phase, 1};
	vrx_root_t          root       = replacement(c) ? (vrx_root_t){VRX_ROOT_EXPORT, PATCH} : (vrx_root_t){VRX_ROOT_PRESENT, color[n - 1].output};
	vrx_root_set_t      set        = {&root, replacement(c) || !work[n - 1].observable};
	vrx_access_t        transfer[] = {plan_device(SECOND, true, VRX_READ), plan_device(PATCH, true, VRX_WRITE)};
	if (replacement(c)) {
		transfer[0].range = plan_range(copy_source(c) * STRIDE, STRIDE);
		transfer[1].range = plan_range(PATCH_CELL * STRIDE, STRIDE);
		work[n]           = (vrx_work_t){.id = PATCH_OP, .kind = VRX_WORK_COPY, .accesses = transfer, .access_count = 2};
	}
	vrx_edge_t edge = {PATCH_OP, 2};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = buffers + n, .buffers = rules, .buffer_count = buffers, .passes = &pass, .pass_count = 1, .work = work, .work_count = n + replacement(c), .choices = &set, .choice_count = 1, .edges = &edge, .edge_count = c->scenario == EARLY});
}

#ifdef VRX_TEST_GROUPING
#include "../grouping/producer.h"
#endif

static bool record(const Case *c, Path path, Layout layout, vrx_backend_t *b, vrx_frame_t *frame, Device device, vrx_execution_plan_t *plan)
{
	vrx_phase_desc_t   phase  = {c->order};
	vrx_pass_desc_t    pass   = {.phases = &phase, .phase_count = 1};
	bool               graph  = path != EXPLICIT;
	vrx_texture_view_t target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	if (path == PLAN)
		CHECK(vrx_frame_begin_plan(frame, b->resources, &b->ring, plan, 0, target));
	else if (graph)
		CHECK(vrx_frame_begin_graph(frame, b->resources, &b->ring, target));
	else
		CHECK(vrx_frame_begin(frame, b->resources, &b->ring, &(vrx_frame_desc_t){&pass, 1}));
	vrx_encoder_t  e    = vrx_frame_encoder(frame, 0);
	vrx_geometry_t mesh = {.vertices = {device.vertices, 0, 2 * TRIANGLE}, .indices = {device.indices, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3};
	if (graph) {
		if (path == GRAPH)
			graph_groups(c, frame, layout);
		CHECK(vrx_graph_mesh(e, (vrx_mesh_t){VERTICES, INDICES}, &mesh));
	}
	vrx_gring_slice_t arrays[2];
	for (unsigned i = 0; i < 2; ++i) {
		vrx_allocation_t alloc = {VRX_ALLOC_INSTANCE, REF_CELLS, {1, STRIDE, STRIDE}};
		unsigned        *data;
		if (graph)
			data = vrx_graph_alloc(e, FIRST + i, &alloc);
		else {
			CHECK(vrx_gring_alloc(&b->ring, &alloc, &arrays[i]));
			data = arrays[i].cpu_ptr;
		}
		CHECK(data);
		for (unsigned k = 0; k < REF_CELLS * STRIDE / sizeof(*data); ++k)
			data[k] = values[i][k * sizeof(*data) / STRIDE];
	}
#ifdef VRX_TEST_GROUPING
	return compact_record(c, path, layout, frame, mesh, arrays);
#else
	for (unsigned i = c->n; i-- > 0;) {
		Draw          d     = c->draw[i];
		vrx_encoder_t enc   = worker(frame, layout, i, c->n);
		uint32_t      flags = VRX_GCMD_INDEXED_LOGICAL_IDS | (d.indivisible ? 0 : VRX_GCMD_INDEXED_BATCHABLE);
		if (graph) {
			vrx_graph_indexed_t input = {
			.id             = group(c, path, d),
			.mesh           = {VERTICES, INDICES},
			.vertex_range   = {3 * d.mesh, 3},
			.instances      = selected(c, d),
			.instance_range = {d.slot % REF_CELLS, d.count},
			.flags          = flags,
			.bindings       = {.slots = {d.pipeline, d.material}, .sequence = d.sequence, .depth = d.depth, .flags = d.flags},
			};
			CHECK(vrx_graph_draw_indexed(enc, &input));
		} else {
			vrx_gring_slice_t  array              = arrays[d.slot / REF_CELLS];
			vrx_gcmd_indexed_t indexed            = {.geometry = mesh, .instances = array.destination, .instance_count = d.count, .instance_owner = array.instance_owner, .flags = flags};
			indexed.geometry.vertices.byte_offset = d.mesh * TRIANGLE;
			indexed.geometry.vertices.byte_size   = TRIANGLE;
			indexed.instances.byte_offset += (d.slot % REF_CELLS) * STRIDE;
			indexed.instances.byte_size = d.count * STRIDE;
			vrx_draw_t meta             = {.sequence = d.sequence, .pipeline = d.pipeline, .material = d.material, .depth = d.depth, .flags = d.flags};
			CHECK(vrx_encoder_indexed(enc, meta, &indexed));
		}
	}
	return true;
#endif
}

static void run(const Case *c, Path path, Layout layout, vrx_compile_mode_t mode, const RefAnswers *answers, vrx_execution_plan_t *plan)
{
	describe(c->name, path, layout, mode);
	vrx_backend_t b;
	test_backend_init(&b, ARENA);
	b.max_instances_per_draw = 2;
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){3, REF_OPS, 1024}));
	CHECK(vrx_backend_begin(&b));
	Device           device   = {test_buffer(&b, VRX_BUFFER_VERTEX, 2 * TRIANGLE), test_buffer(&b, VRX_BUFFER_INDEX, 6),
	            b.ring.uploads->buffers[VRX_FRAME_STORAGE], FIRST};
	bool             recorded = record(c, path, layout, &b, &frame, device, plan);
	vrx_t2cmd_list_t list     = {0};
	bool             compiled = recorded && vrx_frame_compile(&frame, &list, mode);
	if (answers->verdict != REF_OK || c->scenario == INTERIOR || c->scenario == MIXED_EFFECT) {
		CHECK(!compiled && !list.head);
		if (c->scenario == TOO_LARGE)
			CHECK(answers->verdict == REF_UNSUPPORTED);
		if (c->scenario == DUPLICATE)
			CHECK(answers->verdict == REF_INVALID);
		if (c->scenario == EARLY)
			CHECK(answers->verdict == REF_UNSAFE && strstr(vrx_logical_error(), "cycle"));
		if (c->scenario == INTERIOR || c->scenario == MIXED_EFFECT)
			CHECK(answers->verdict == REF_OK && strstr(vrx_logical_error(), c->scenario == INTERIOR ? "boundary inside" : "side effect"));
		report(answers, NULL);
	} else {
		CHECK(compiled && answers->verdict == REF_OK);
#ifdef VRX_TEST_GROUPING
		if (c->scenario == GAPS)
			reject_member(&frame, layout, path, mode, &list);
#endif
		for (unsigned i = 0; i < 2; ++i) {
			vrx_version_t v;
			CHECK(vrx_upload_version(&list, i, FIRST + i, &v));
			CHECK(v.extent.buffer.buffer.id == device.storage.id && v.extent.buffer.byte_offset == i * STRIDE * REF_CELLS);
			CHECK(v.extent.buffer.byte_size == STRIDE * REF_CELLS && b.ring.uploads->owners[i].request == i);
		}
		/* Observe the initial reservation at exit unless the graph
		 * selects a named replacement for export. The joined root
		 * supplies the query only, never the source or its value. */
		if (path != EXPLICIT) {
			const vrx_logical_desc_t *joined = &frame.recording->joined->desc;
			vrx_root_set_t            roots  = path == PLAN ? vrx_plan_definition(plan)->choices[frame.recording->plan.choice] : (vrx_root_set_t){joined->roots, joined->root_count};
			for (unsigned i = 0; i < roots.count; ++i)
				if (roots.roots[i].kind == VRX_ROOT_EXPORT)
					device.exit_version = roots.roots[i].version;
		}
		Expansion actual;
		decode(&list, device, &actual);
		report(answers, &actual);
#ifdef VRX_TEST_GROUPING
		compact_check(c, path, mode, &b, &list, &actual, &frame);
#endif
		switch (c->scenario) {
		case UI:
			exercise(CHANGE_MESH, &list, device, answers, &actual);
			break;
		case OWNERS:
			exercise(CHANGE_SEQUENCE, &list, device, answers, &actual);
			exercise(CHANGE_OWNER, &list, device, answers, &actual);
			exercise(SWAP_INDEPENDENT, &list, device, answers, &actual);
			break;
		case EFFECTS:
			exercise(REVERSE_EFFECTS, &list, device, answers, &actual);
			if (path != EXPLICIT)
				exercise(CHANGE_LOAD, &list, device, answers, &actual);
			break;
		case EQUAL_WRITE:
			exercise(EARLY_COPY, &list, device, answers, &actual);
			break;
		case MEMBER_SPLIT:
		case SPLIT:
			exercise(RESET_LOCAL, &list, device, answers, &actual);
			break;
		case FIXED:
			exercise(SPLIT_FIXED, &list, device, answers, &actual);
			break;
		case BOUNDARY:
			exercise(CHANGE_BASE, &list, device, answers, &actual);
			exercise(path != EXPLICIT ? CHANGE_GROUP : REMOVE_BREAK, &list, device, answers, &actual);
			break;
		case MOVING_CUT:
			CHECK(actual.trace.run[1].step.name == 3);
			exercise(REMOVE_BREAK, &list, device, answers, &actual);
			break;
		case INNER_JOIN:
			CHECK(actual.cuts == (mode == VRX_COMPILE_OPTIMIZED ? 1u : 3u));
			break;
		default:
			break;
		}
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	CHECK(vrx_backend_cancel(&b));
	CHECK(vrx_backend_fini(&b));
}

void test_compiler(void)
{
	static RefAnswers answers;
	for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
		const Case *c = &cases[i];
		for (int path = EXPLICIT; path <= PLAN; ++path) {
			if (path != EXPLICIT && (c->scenario == MOVING_CUT || c->scenario == INNER_JOIN))
				continue;
			if (path == EXPLICIT && (replacement(c) || c->scenario == INTERIOR || c->scenario == MIXED_EFFECT))
				continue;
			describe(c->name, path, CONTIGUOUS, VRX_COMPILE_OPTIMIZED);
			enumerate(c, path, &answers);
			if (path == PLAN)
				describe_setup(c->name);
			vrx_execution_plan_t *plan = path == PLAN ? draw_plan(c) : NULL;
			if (path == PLAN && c->scenario == EARLY) {
				CHECK(!plan && strstr(vrx_logical_error(), "cycle"));
				report(&answers, NULL);
				continue;
			}
			CHECK(path != PLAN || plan);
			for (int layout = 0; layout < LAYOUTS; ++layout)
				for (int mode = VRX_COMPILE_OPTIMIZED; mode <= VRX_COMPILE_REFERENCE; ++mode)
					run(c, path, layout, mode, &answers, plan);
			vrx_plan_release(plan);
		}
	}
}
