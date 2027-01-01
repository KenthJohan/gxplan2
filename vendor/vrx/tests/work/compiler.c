#include "check.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const policy_name[] = {"stable", "adjacent", "class", "select"};

enum {
	GAIN,
	TIE,
	LOSS,
	CLASS_GAIN,
	CLASS_TIE,
	STABLE,
	ADJACENT,
	GROUPED,
	SELECTED,
	MINIMUM,
	INVALID,
	UNSAFE,
	UNSUPPORTED,
	BETTER,
	EQUAL,
	WORSE,
	DIRECT,
	EXCHANGE,
	MERGE,
	BOTH,
	COLUMNS
};

typedef struct {
	unsigned faults[WORK_POLICIES], layouts;
	unsigned total[COLUMNS];
} Counts;

/* Hand witnesses from the worked examples. In the paired order both
 * writes precede both reads. Each step has exactly one record. */
typedef struct {
	const char *names, *paired, *shared;
	unsigned    shared_cuts;
} StorageExample;

typedef struct {
	const char *offsets;
	int         locations, retained, minimum;
	const char *witness;
	unsigned    cuts;
} BindingResult;

_Noreturn void failed(int line, const char *file, const char *test)
{
	fprintf(stderr, "%s:%d: %s\n", file, line, test);
	exit(EXIT_FAILURE);
}

typedef struct {
	const Input *input;
	unsigned    *classified;
} Classifier;

static bool valid(const work_operation *op)
{
	const Function *fn    = op->function;
	size_t          cells = 0;
	for (size_t r = 0; r < op->record_count; ++r)
		for (size_t k = 0; k < op->records[r].read_count; ++k)
			cells += op->records[r].reads[k].region.count;
	switch (fn->kind) {
	case REF_LITERAL:
		return op->record_count == 1 && !op->records[0].read_count;
	case REF_ADD:
		return cells == 1;
	case REF_MAXIMUM:
		return cells > 0;
	default:
		return false;
	}
}

static work_location locate(const void *ctx, work_id v, size_t c)
{
	const RefBinding *binding = ctx;
	CHECK(v <= REF_VERSIONS && c < REF_CELLS);
	RefLocation at = binding->cell[v][c];
	return (work_location){at.allocation, at.offset};
}

static work_support classify(const void *ctx, const work_operation *op)
{
	const Classifier *in = ctx;
	CHECK(op->id <= REF_OPS);
	CHECK(!(*in->classified & (1u << op->id)));
	*in->classified |= 1u << op->id;
	return in->input->support[op->id];
}

static void translate(Input *in, const Case *test)
{
	const RefProgram *p = &test->program;
	*in                 = (Input){.binding = test->binding, .profile = test->profile};
	in->program         = (work_program){in->versions, p->nversions, in->ops, p->nops, in->outputs, p->noutputs, in->pairs, p->npairs, valid};
	for (int bits = 0; bits < 1 << REF_CELLS; ++bits) {
		work_region *set = in->sets + bits;
		set->cells       = in->cells[bits];
		for (int c = 0; c < REF_CELLS; ++c)
			if (bits & (1 << c))
				in->cells[bits][set->count++] = c;
	}
	for (int v = 0; v < p->nversions; ++v) {
		const RefVersion *src = p->version + v;
		in->versions[v]       = (work_version){src->name, src->extent, src->parent, src->imported, in->entry[v]};
		memcpy(in->entry[v], src->entry, sizeof(src->entry));
	}
	for (int i = 0; i < p->nops; ++i) {
		const RefOperation *a = p->op + i;

		const RefStep *s = &a->step;
		in->fn[i].kind   = s->function;
		memcpy(in->fn[i].parameter, s->parameter, sizeof(s->parameter));
		memcpy(in->events[i], a->event, sizeof(a->event));
		in->ops[i]           = (work_operation){s->name, in->fn + i, in->records[i], s->nrecords, in->writes[i], s->nwrites,
		          in->events[i], a->nevents, a->before, a->after};
		in->support[s->name] = (work_support){!test->profile.unsupported[s->name], a->batch_class};
		for (int j = 0; j < s->nrecords; ++j) {
			const RefRecord *r = s->record + j;
			in->payload[i][j]  = (Payload){r->label, r->local, r->constant};
			in->records[i][j]  = (work_record){r->ordinal, &in->payload[i][j], in->reads[i][j], r->nreads, (a->splits & (1u << j)) != 0};
			for (int k = 0; k < r->nreads; ++k) {
				RefSelection sel   = r->read[k];
				in->reads[i][j][k] = (work_read){sel.version, in->sets[sel.region]};
			}
		}
		for (int w = 0; w < s->nwrites; ++w) {
			RefWrite x       = s->write[w];
			in->writes[i][w] = (work_write){x.version, in->sets[x.possible], in->sets[x.guaranteed]};
		}
	}
	for (int i = 0; i < p->noutputs; ++i) {
		RefOutput out  = p->output[i];
		in->outputs[i] = (work_output){out.name, {out.select.version, in->sets[out.select.region]}};
	}
	for (int i = 0; i < p->npairs; ++i)
		in->pairs[i] = (work_pair){p->pair[i].first, p->pair[i].second};
}

void begin_comparison(Comparison *c, const char *title, unsigned variant, const Case *test)
{
	c->title   = title;
	c->variant = variant;
	ref_enumerate(&test->program, &test->binding, &test->profile, &c->answers);
	CHECK(c->answers.verdict != REF_LIMIT);
	translate(&c->input, test);
	c->live    = 0;
	c->sources = c->edges = 0;
	memset(c->required, 0, sizeof(c->required));
	memset(c->reasons, 0, sizeof(c->reasons));
	for (int i = 0; i < WORK_POLICIES; ++i)
		c->choice[i] = (Choice){0};
	/* A must precede B exactly when it occurs earlier in every
	 * logical order, including orders unsafe for this binding. */
	for (int i = 0; i < c->answers.logical; ++i) {
		const RefTrace *t       = &c->answers.order[i].trace;
		unsigned        earlier = 0;
		for (int j = 0; j < t->nsteps; ++j) {
			int id          = t->run[j].step.name;
			c->required[id] = i ? c->required[id] & earlier : earlier;
			earlier |= 1u << id;
		}
		CHECK(!i || earlier == c->live);
		c->live = earlier;
	}
}

static bool matches_dependencies(const Comparison *c, const work_plan *p, unsigned reasons[][REF_OPS + 1])
{
	unsigned previous = 0, ancestors[REF_OPS + 1] = {0};
	for (size_t i = 0; i < p->dependency_count; ++i) {
		work_dependency d = p->dependencies[i];
		work_id         a = d.pair.before, b = d.pair.after;
		if (a > REF_OPS || b > REF_OPS || !(c->live & (1u << a)) || !(c->live & (1u << b)))
			return false;
		unsigned key = a * (REF_OPS + 1) + b;
		if (key <= previous || !d.reasons || (d.reasons & ~(WORK_DATA | WORK_ORDER)))
			return false;
		previous      = key;
		reasons[a][b] = d.reasons;
	}
	for (size_t i = 0; i < p->step_count; ++i) {
		work_id b = p->steps[i].operation->id;
		for (int a = 1; a <= REF_OPS; ++a)
			if (reasons[a][b])
				ancestors[b] |= ancestors[a] | (1u << a);
		if (ancestors[b] != c->required[b])
			return false;
	}
	return true;
}

static bool matches_classes(const Input *in, const work_plan *p)
{
	size_t b = 0, pos = 0;
	for (size_t i = 0; i < p->step_count; ++i) {
		const work_operation *op = p->steps[i].operation;
		for (size_t r = 0; r < op->record_count; ++r) {
			CHECK(b < p->batch_count);
			work_batch batch = p->batches[b];
			if (batch.batch_class != in->support[op->id].batch_class)
				return false;
			if (++pos == batch.first + batch.count)
				++b;
		}
	}
	return b == p->batch_count;
}

static bool rejected(const work_plan *p, work_diagnostic d, RefVerdict verdict)
{
	if (!d.message || p->steps || p->sources || p->outputs || p->dependencies || p->batches ||
	    p->step_count || p->source_count || p->output_count || p->dependency_count || p->batch_count)
		return false;
	switch (verdict) {
	case REF_INVALID:
		return d.status == WORK_INVALID || d.status == WORK_CYCLE;
	case REF_UNSAFE:
		return d.status == WORK_UNSAFE;
	case REF_UNSUPPORTED:
		return d.status == WORK_UNSUPPORTED;
	default:
		return false;
	}
}

static const RefOrder *match(const RefAnswers *a, const work_plan *p, Schedule *result)
{
	CHECK(p->step_count <= REF_OPS);
	for (size_t i = 0; i < p->step_count; ++i)
		result->names[i] = '0' + p->steps[i].operation->id;
	return find_order(a, "12345", result->names);
}

static bool accepted(Comparison *c, const work_plan *p, work_policy policy, unsigned classified)
{
	const RefAnswers *a = &c->answers;

	unsigned edges[REF_OPS + 1][REF_OPS + 1] = {0};

	Choice         *choice = &c->choice[policy];
	const RefOrder *order  = match(a, p, &choice->partition);
	if (!order || order->minimum < 0 || p->batch_count != (size_t)order->minimum ||
	    classified != c->live || !matches_classes(&c->input, p) || !matches_dependencies(c, p, edges))
		return false;

	/* All policies must publish exactly the same semantic edges. */
	if (c->choice[WORK_STABLE].order) {
		if (c->sources != p->source_count || c->edges != p->dependency_count || memcmp(c->reasons, edges, sizeof(edges)))
			return false;
	} else {
		c->sources = p->source_count;
		c->edges   = p->dependency_count;
		memcpy(c->reasons, edges, sizeof(edges));
	}

	Replay actual = execute(p);
	if (actual.stale || actual.cuts != latest_cuts(order) || !matches_storage(p, &c->input.binding, order))
		return false;
	choice->order          = order;
	choice->partition.cuts = actual.cuts;
	return ref_check(a, &actual.trace, actual.cuts) == (order->minimum == a->minimum ? REF_OK : REF_NONMINIMAL);
}

work_plan check_policy(Comparison *c, work_policy policy)
{
	work_plan         plan;
	unsigned          classified = 0;
	Classifier        context    = {&c->input, &classified};
	const RefProfile *p          = &c->input.profile;
	work_profile      profile    = {p->capacity, p->carry, p->binding_supported, classify, &context};
	work_binding      binding    = {locate, &c->input.binding};

	work_diagnostic   d  = compile_comparison(&c->input.program, binding, profile, policy, &c->choice[policy].stats, &plan);
	const RefAnswers *a  = &c->answers;
	bool              ok = a->verdict == REF_OK ? d.status == WORK_OK && accepted(c, &plan, policy, classified) :
	                                              rejected(&plan, d, a->verdict);
	if (!ok) {
		fprintf(stderr, "%s, variant %u, %s\nreference=%d %s logical=%d safe=%d partitions=%d min=%d\n"
		                "compiler=%d %s (%zu,%zu) reasons=%u steps=%zu batches=%zu\n",
		c->title, c->variant, policy_name[policy], a->verdict, a->error ? a->error : "", a->logical, a->safe, a->partitions, a->minimum,
		d.status, d.message ? d.message : "", d.first, d.second, d.reasons, plan.step_count, plan.batch_count);
		exit(EXIT_FAILURE);
	}
	c->choice[policy].diagnostic = d;
	return plan;
}

/* Among feasible single adjacent swaps of the stable order, the first
 * strict improvement of minimum cost wins. Query only exhaustive orders. */
static const RefOrder *best_exchange(const RefAnswers *answers, const Choice *stable)
{
	const RefOrder *best = stable->order;
	for (int i = 1; i < stable->order->trace.nsteps; ++i) {
		Schedule swap     = stable->partition;
		swap.names[i - 1] = stable->partition.names[i];
		swap.names[i]     = stable->partition.names[i - 1];

		const RefOrder *other = find_order(answers, "12345", swap.names);
		if (other && other->minimum >= 0 && other->minimum < best->minimum)
			best = other;
	}
	return best;
}

static void record(Counts *s, const Comparison *c)
{
	const RefAnswers *a     = &c->answers;
	work_diagnostic   first = c->choice[WORK_STABLE].diagnostic;
	for (int i = 1; i < WORK_POLICIES; ++i) {
		work_diagnostic d = c->choice[i].diagnostic;
		CHECK(first.status == d.status && first.first == d.first && first.second == d.second && first.reasons == d.reasons);
		CHECK(d.status == WORK_OK || !strcmp(first.message, d.message));
	}
	if (a->verdict != REF_OK) {
		s->total[INVALID] += a->verdict == REF_INVALID;
		s->total[UNSAFE] += a->verdict == REF_UNSAFE;
		s->total[UNSUPPORTED] += a->verdict == REF_UNSUPPORTED;
		return;
	}
	const Choice *stable = &c->choice[WORK_STABLE], *exchange = &c->choice[WORK_ADJACENT];
	const Choice *group = &c->choice[WORK_BY_CLASS], *select = &c->choice[WORK_SELECT];
	int           base = stable->order->minimum, cost = exchange->order->minimum;
	int           grouped = group->order->minimum, selected = select->order->minimum;
	CHECK(exchange->order == best_exchange(a, stable) && cost <= base);
	CHECK(group->order == stable->order || grouped < base);
	CHECK((group->order == stable->order) == !group->stats.committed);
	CHECK(group->stats.saved == (size_t)(base - grouped));
	const Choice *winner = grouped <= cost ? group : exchange;
	CHECK(select->order == winner->order && select->partition.cuts == winner->partition.cuts && selected <= cost);

	unsigned *total = s->total;
	total[GAIN] += cost < base;
	total[TIE] += cost == base;
	total[LOSS] += cost > base;
	++total[grouped < base ? CLASS_GAIN : CLASS_TIE];
	total[BETTER] += selected < cost;
	total[EQUAL] += selected == cost;
	total[WORSE] += selected > cost;
	total[STABLE] += base;
	total[ADJACENT] += cost;
	total[GROUPED] += grouped;
	total[SELECTED] += selected;
	total[MINIMUM] += a->minimum;
	bool trials = select->stats.trials != 0, merge = select->stats.regions != 0;
	++total[merge ? (trials ? BOTH : MERGE) : (trials ? EXCHANGE : DIRECT)];
}

/* Only mutation controls see the live scheduling plan. Rebuild their
 * declarations from the untouched case after releasing the prior plan. */
typedef struct {
	Comparison *c;
	work_plan  *plan;
	work_policy policy;
	unsigned   *faults;
} Probe;

typedef void (*Inspect)(Probe probe);

static work_status compare(Comparison *c, Counts *s, const char *title, const Case *test, unsigned variant, Inspect inspect)
{
	begin_comparison(c, title, variant, test);
	for (work_policy policy = WORK_STABLE; policy < WORK_POLICIES; ++policy) {
		if (inspect && policy != WORK_STABLE)
			translate(&c->input, test);
		work_plan plan = check_policy(c, policy);
		if (inspect)
			inspect((Probe){c, &plan, policy, &s->faults[policy]});
		work_plan_fini(&plan);
	}
	record(s, c);
	return c->choice[WORK_STABLE].diagnostic.status;
}

static Replay fault(Probe p, RefVerdict expected)
{
	Replay actual = execute(p.plan);
	CHECK(ref_check(&p.c->answers, &actual.trace, actual.cuts) == expected);
	++*p.faults;
	return actual;
}

static void swap_steps(work_plan *p)
{
	work_step saved = p->steps[0];
	p->steps[0]     = p->steps[1];
	p->steps[1]     = saved;
}

/* Every operation permutation must reproduce the base observations.
 * Run the hand checks on each, before the next case takes its place. */
typedef void (*Witness)(const Comparison *);

static void row(Comparison *c, Counts *s, const char *title, const Case *test, int safe, int partitions, int minimum, Witness witness)
{
	Schedule expected[WORK_POLICIES];
	int      n = test->program.nops, count = permutations(n);
	for (int k = 0; k <= count; ++k) {
		Case t = *test;
		if (k) {
			RefProgram *p = &t.program;
			for (int i = 0; i < p->nversions; ++i)
				p->version[i] = test->program.version[p->nversions - i - 1];
			int indices[REF_OPS];
			permutation(n, k - 1, indices, false);
			for (int i = 0; i < n; ++i)
				p->op[i] = test->program.op[indices[i]];
			reverse_lists(p, &test->program);
			++s->layouts;
		}
		compare(c, s, title, &t, k, NULL);
		const RefAnswers *a = &c->answers;
		CHECK(a->safe == safe && a->partitions == partitions && a->minimum == minimum);
		for (int i = 0; i < WORK_POLICIES; ++i) {
			Schedule actual = c->choice[i].partition;
			if (k) {
				CHECK(actual.cuts == expected[i].cuts && !strcmp(actual.names, expected[i].names));
				continue;
			}
			expected[i] = actual;
			int cost    = c->choice[i].order->minimum;
			printf("%-26s %-8s order=%s cuts=%u batches=%d order_min=%d global_min=%d\n",
			title, policy_name[i], actual.names, actual.cuts, cost, cost, minimum);
		}
		if (witness)
			witness(c);
	}
}

static void overwrite(Probe p)
{
	swap_steps(p.plan);
	p.plan->batches[0].batch_class = 'W';
	p.plan->batches[1].batch_class = 'E';
	CHECK(matches_classes(&p.c->input, p.plan));
	Replay wrong = fault(p, REF_WRONG_TRACE);
	CHECK(wrong.stale && wrong.trace.run[1].read[0][0][0].writer == 2);
	CHECK(wrong.trace.event[0].value == 9 && wrong.trace.output[0].cell[0].value == 9);
}

static void replacement(Comparison *c, Counts *s)
{
	Case        t = replacement_case();
	RefProgram *p = &t.program;
	row(c, s, "replacement separate", &t, 2, 3, 2, NULL);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	row(c, s, "replacement shared", &t, 1, 1, 3, NULL);

	/* Swapping the first two steps preserves the exit, both payloads
	 * and the requested versions. The actual first read gets B's tag. */
	p->version[0].entry[0] = 9;
	compare(c, s, "equal replacement", &t, 0, overwrite);
	before(&t, 2, 1);
	t.profile.binding_supported = false;
	CHECK(compare(c, s, "unsafe before unsupported", &t, 0, NULL) == WORK_UNSAFE);
	t.profile.binding_supported = true;
	p->noutputs = p->op[0].nevents = p->op[2].nevents = 0;
	t.profile.capacity                                = 0;
	compare(c, s, "no roots", &t, 0, NULL);
	for (int policy = 0; policy < WORK_POLICIES; ++policy)
		CHECK(!c->choice[policy].order->trace.nsteps && !c->sources && !c->choice[policy].order->minimum);
}

static void bridge(Probe p)
{
	CHECK(p.c->reasons[1][3] == WORK_ORDER && p.plan->dependency_count == 1 && p.plan->batch_count == 1);
	p.plan->dependency_count = 0;
	CHECK(!matches_dependencies(p.c, p.plan, (unsigned[REF_OPS + 1][REF_OPS + 1]){{0}}));
	++*p.faults;
	p.plan->dependency_count = 1;
	swap_steps(p.plan);
	fault(p, REF_WRONG_TRACE);
}

static void alternate_order(Probe p)
{
	CHECK(!p.plan->dependency_count && p.c->answers.logical == 2);
	swap_steps(p.plan);
	/* Positive control. A distinct legal order has the same cuts.
	 * The unread definition moves with its writer to instant four. */
	p.plan->sources[0].first = p.plan->sources[0].last = 4;
	Replay alternate                                   = execute(p.plan);
	CHECK(ref_check(&p.c->answers, &alternate.trace, alternate.cuts) == REF_OK);
	CHECK(matches_storage(p.plan, &p.c->input.binding, match(&p.c->answers, p.plan, &(Schedule){0})));
}

static void effects(Comparison *c, Counts *s)
{
	Case t = effects_case();
	row(c, s, "dead reader", &t, 1, 2, 1, NULL);
	t.program.op[1].before = t.program.op[1].after = true;
	t.profile.unsupported[2]                       = true;
	compare(c, s, "dead breaks and capabilities", &t, 0, bridge);
	t.program.npairs = 1;
	compare(c, s, "data only through dead work", &t, 0, alternate_order);
	t.program.npairs         = 2;
	t.profile.unsupported[2] = false;
	t.program.op[1].before = t.program.op[1].after = false;
	output(&t, 8, 2, 1);
	row(c, s, "live reader", &t, 1, 1, 3, NULL);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	before(&t, 1, 2);
	compare(c, s, "read then replace in one step", &t, 0, NULL);
	CHECK(c->reasons[1][2] == (WORK_DATA | WORK_ORDER) && c->edges == 2);
	output(&t, 7, 1, 1);
	CHECK(compare(c, s, "overlapping exports", &t, 0, NULL) == WORK_UNSAFE);
}

static void inherited(Probe p)
{
	CHECK(p.c->reasons[1][5] == WORK_DATA && !p.c->reasons[3][5]);

	const RefOrder *o = p.c->choice[p.policy].order;
	p.plan->sources[0].last--;
	CHECK(!matches_storage(p.plan, &p.c->input.binding, o));
	++*p.faults;
	p.plan->sources[0].last++;
	p.plan->sources[0].location.offset++;
	CHECK(!matches_storage(p.plan, &p.c->input.binding, o));
	++*p.faults;
	p.plan->sources[0].location.offset--;
	/* A different named request reaching exactly the same memory. */
	p.c->input.reads[4][0][0].version = 1;
	fault(p, REF_WRONG_TRACE);
}

static void partial(Comparison *c, Counts *s)
{
	Case t = partial_replacement('r');
	row(c, s, "partial separate", &t, 8, 22, 2, NULL);
	for (int c = 0; c < 3; ++c)
		t.binding.cell[2][c] = t.binding.cell[1][c];
	row(c, s, "partial shared", &t, 3, 5, 3, NULL);
	compare(c, s, "inherited selection", &t, 0, inherited);
}

static void possible(Comparison *c, Counts *s)
{
	Case t = possible_case();
	row(c, s, "possible separate", &t, 2, 2, 2, NULL);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	row(c, s, "possible shared", &t, 1, 1, 2, NULL);
	read_one(&t, 2, 2, 1);
	CHECK(compare(c, s, "may-write hides parent", &t, 0, NULL) == WORK_INVALID);
	t.program.noutputs = 0;
	CHECK(compare(c, s, "dead undefined read", &t, 0, NULL) == WORK_INVALID);
}

static void first_writer(const Comparison *c, int id)
{
	CHECK(c->answers.safe == 1);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(c->choice[i].order->trace.run[0].step.name == id);
}

static void reuse(Comparison *c, Counts *s)
{
	const Case shared = writers_case();
	Case       t      = shared;
	row(c, s, "writers shared", &t, 2, 2, 4, NULL);
	t.binding.cell[2][0].allocation = 2;
	row(c, s, "writers separate", &t, 6, 18, 2, NULL);
	t = shared;
	for (int i = 1; i <= 2; ++i) {
		t.program.npairs = 0;
		before(&t, i, 3 - i);
		compare(c, s, "forced writer direction", &t, 0, NULL);
		first_writer(c, i);
	}

	/* Name Q first so that the minimum-ready policy actively opposes
	 * the P -> D -> Q requirement. D always reads P, with no live result. */
	t = shared;

	RefProgram *p = &t.program;
	p->nops       = 5;
	p->op[4].step = (RefStep){.name = 5, .nrecords = 1};
	read_one(&t, 5, 2, 1);
	before(&t, 5, 1);
	before(&t, 2, 5);
	compare(c, s, "P -> D -> Q", &t, 0, NULL);
	first_writer(c, 2);
	CHECK(c->choice[WORK_STABLE].order->trace.nsteps == 4 && c->reasons[2][1] == WORK_ORDER);
	--p->npairs;
	compare(c, s, "only D -> Q, read retained", &t, 0, NULL);
	CHECK(c->answers.safe == 2 && c->answers.partitions == 2 && !c->reasons[2][1]);
	/* Choosing Q first after culling is legal. Declaring Q -> P before
	 * culling closes Q -> P -(data)-> D -> Q. Force each direction by
	 * ordering the first writer before the other writer's live reader. */
	before(&t, 1, 2);
	CHECK(compare(c, s, "mixed cycle through omitted D", &t, 0, NULL) == WORK_CYCLE);
	--p->npairs;
	for (int i = 1; i <= 2; ++i) {
		before(&t, i, 5 - i);
		compare(c, s, "D -> Q plus live reader constraint", &t, 0, NULL);
		first_writer(c, i);
		--p->npairs;
	}
	/* With the original names again, the lower version's reader must
	 * follow writer 2. Choosing version 1 first forces a retry. */
	t = shared;
	before(&t, 2, 3);
	compare(c, s, "backtrack on reader constraint", &t, 0, NULL);
	first_writer(c, 2);
	before(&t, 1, 4);
	compare(c, s, "both directions cyclic", &t, 0, NULL);
	CHECK(c->answers.logical > 0 && c->choice[WORK_STABLE].diagnostic.status == WORK_UNSAFE);
	t                           = shared;
	t.program.version[1].parent = 1;
	before(&t, 2, 1);
	compare(c, s, "ancestry alone supplies no ordering", &t, 0, NULL);
	first_writer(c, 2);
}

/* Query the exhaustive trace for a named order. The policy's own trace
 * and actual cuts were decoded and checked separately by compare(). */
static RefVerdict partition_verdict(const Comparison *c, const char *names, const char *order, unsigned cuts)
{
	const RefOrder *o = find_order(&c->answers, names, order);
	CHECK(o);
	return ref_check(&c->answers, &o->trace, cuts);
}

/* Number distinct offsets in one allocation by first occurrence in
 * the live cell list. Renaming locations never adds a binding. */
static BindingResult measure_binding(Comparison *c, Counts *s, unsigned variant, StorageExample example, Case *t, RefLocation *cells[], const char *offsets,
int expected_minimum, int expected_retained)
{
	const unsigned paired_cuts = 1u << 1; /* Cut after the second writer. */
	BindingResult  result      = {.offsets = offsets, .retained = -1};
	for (int i = 0; offsets[i]; ++i) {
		int offset = offsets[i] - '0';
		CHECK(offset >= 0 && offset <= result.locations);
		result.locations += offset == result.locations;
		*cells[i] = (RefLocation){1, offset};
	}
	compare(c, s, example.names, t, variant, NULL);
	result.minimum = c->answers.minimum;
	CHECK(result.minimum == expected_minimum);
	RefVerdict paired = partition_verdict(c, example.names, example.paired, paired_cuts);
	CHECK(paired == (result.minimum == 2 ? REF_OK : REF_UNSAFE));
	if (expected_minimum < 0) {
		CHECK(c->answers.verdict == REF_UNSAFE && !c->answers.safe && !c->answers.partitions);
		return result;
	}
	CHECK(c->answers.verdict == REF_OK && c->sources == strlen(offsets));
	const Choice *retained = &c->choice[WORK_ADJACENT];
	result.retained        = retained->order->minimum;
	CHECK(result.retained == expected_retained && result.retained >= result.minimum);

	/* The shared partition remains legal with separate storage, but
	 * becomes nonminimal. Record a witness for the actual minimum. */
	RefVerdict shared = partition_verdict(c, example.names, example.shared, example.shared_cuts);
	CHECK(shared == (paired == REF_OK ? REF_NONMINIMAL : REF_OK));
	result.witness = paired == REF_OK ? example.paired : example.shared;
	result.cuts    = paired == REF_OK ? paired_cuts : example.shared_cuts;
	printf("%s offsets=%s retained=%d order=", example.names, offsets, result.retained);
	for (int j = 0; j < retained->order->trace.nsteps; ++j)
		putchar(example.names[retained->order->trace.run[j].step.name - 1]);
	printf(" cuts=%u minimum=%d witness=%s cuts=%u\n",
	retained->partition.cuts, result.minimum, result.witness, result.cuts);
	return result;
}

static void budgets(const char *names, const BindingResult results[], int count, int limit,
const int expected[], const int retained[])
{
	for (int k = 1; k <= limit; ++k) {
		const BindingResult *best   = NULL;
		int                  fewest = -1;
		for (int i = 0; i < count; ++i) {
			const BindingResult *r = results + i;
			if (r->locations > k || r->minimum < 0)
				continue;
			if (!best || r->minimum < best->minimum)
				best = r;
			if (fewest < 0 || r->retained < fewest)
				fewest = r->retained;
		}
		CHECK((best ? best->minimum : -1) == expected[k - 1] && fewest == retained[k - 1]);
		printf("%s budget=%d ", names, k);
		if (best)
			printf("retained=%d minimum=%d offsets=%s order=%s cuts=%u\n",
			fewest, best->minimum, best->offsets, best->witness, best->cuts);
		else
			puts("infeasible");
	}
}

static void storage_choices(Comparison *c, Counts *s)
{
	StorageExample two  = {"PQAB", "PQAB", "PAQB", 7};
	Case           t    = writers_case();
	RefLocation   *pq[] = {&t.binding.cell[1][0], &t.binding.cell[2][0]};
	BindingResult  writers_result[2];
	writers_result[0] = measure_binding(c, s, 0, two, &t, pq, "00", 4, 4);
	writers_result[1] = measure_binding(c, s, 1, two, &t, pq, "01", 2, 2);
	budgets(two.names, writers_result, 2, 2, (int[]){4, 2}, (int[]){4, 2});

	/* x[2] is dead and y[0] resolves to x[0]. Of the six ways to
	 * share one pair, only x[1] with y[1] or y[2] can preserve exit. */
	static const struct {
		const char *offsets;
		int         minimum;
	} bindings[] = {
	{"0000", -1},
	{"0001", -1},
	{"0010", -1},
	{"0011", -1},
	{"0100", -1},
	{"0101", -1},
	{"0110", -1},
	{"0111", -1},
	{"0012", -1},
	{"0102", -1},
	{"0112", 3},
	{"0120", -1},
	{"0121", 3},
	{"0122", -1},
	{"0123", 2},
	};
	enum { count = sizeof(bindings) / sizeof(*bindings) };
	for (int late = 0; late <= 1; ++late) {
		t                    = partial_replacement('r');
		StorageExample patch = {late ? "PQRLU" : "PQURL", "PURL", "PRLU", 5};
		if (late) {
			/* Change stable IDs once, then hold them fixed for every binding. */
			t.program.op[2].step.name = 5;
			t.program.op[3].step.name = 3;
			t.program.op[4].step.name = 4;
		}
		RefLocation *cells[] = {
		&t.binding.cell[1][0],
		&t.binding.cell[1][1],
		&t.binding.cell[2][1],
		&t.binding.cell[2][2],
		};
		BindingResult results[count];
		for (int i = 0; i < count; ++i) {
			int minimum  = bindings[i].minimum;
			int retained = late && minimum == 2 ? 3 : minimum;
			results[i]   = measure_binding(c, s, i, patch, &t, cells, bindings[i].offsets, minimum, retained);
		}
		budgets(patch.names, results, count, 4, (int[]){-1, -1, 3, 2}, (int[]){-1, -1, 3, late ? 3 : 2});
	}
}

static void metadata(Probe p)
{
	Input *in               = &p.c->input;
	in->payload[0][2].local = 0;
	fault(p, REF_WRONG_TRACE);
	in->payload[0][2].local   = 2;
	in->records[0][1].ordinal = 0;
	fault(p, REF_WRONG_TRACE);
	in->records[0][1].ordinal = 1;
	/* Lose the repeated middle record but still read 4 and 8. */
	in->records[0][1]           = in->records[0][2];
	in->ops[0].record_count     = 2;
	p.plan->steps[0].read_count = 2;
	p.plan->steps[0].reads[1]   = p.plan->steps[0].reads[2];
	p.plan->batches[0].count    = 2;
	p.plan->batch_count         = 1;
	CHECK(fault(p, REF_WRONG_TRACE).trace.output[0].cell[0].value == 8);
}

static void duplicate(Probe p)
{
	/* Immediately after losing the middle record, the very same
	 * input must again yield all three records and the original cut. */
	CHECK(p.plan->steps[0].operation->record_count == 3 && p.c->choice[p.policy].partition.cuts == 2);
	p.c->input.ops[0].event_count = 2;
	p.c->input.events[0][1]       = p.c->input.events[0][0];
	fault(p, REF_WRONG_TRACE);
	p.c->input.ops[0].event_count = 1;
	p.plan->batches[0].count      = 3;
	p.plan->batch_count           = 1;
	fault(p, REF_UNSUPPORTED);
}

static void forbidden_split(Probe p)
{
	CHECK(p.plan->batch_count == 2 && p.plan->batches[0].count == 1);
	p.plan->batches[0].count = 2;
	p.plan->batches[1].first = 2;
	p.plan->batches[1].count = 1;
	fault(p, REF_BAD_CUT);
}

static void repeated(Comparison *c, Counts *s)
{
	Case          t  = repeated_case(99);
	RefOperation *op = t.program.op;
	row(c, s, "repeated", &t, 1, 3, 2, NULL);
	compare(c, s, "split record metadata", &t, 0, metadata);
	compare(c, s, "duplicate event at split", &t, 0, duplicate);
	op->splits = 1;
	compare(c, s, "only first gap allowed", &t, 0, forbidden_split);
	op->splits = 0;
	CHECK(compare(c, s, "no permission", &t, 0, NULL) == WORK_UNSUPPORTED);
	op->splits      = 3;
	t.profile.carry = false;
	CHECK(compare(c, s, "no snapshot", &t, 0, NULL) == WORK_UNSUPPORTED);
	t.profile.capacity = 3;
	/* After rejection, raising capacity alone makes a single batch
	 * possible. No rejected diagnostic or former split can persist. */
	CHECK(compare(c, s, "capacity compensates", &t, 0, NULL) == WORK_OK);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(!c->choice[i].diagnostic.message && c->choice[i].order->minimum == 1 && !c->choice[i].partition.cuts);
	t.profile.unsupported[1] = true;
	CHECK(compare(c, s, "unsupported function", &t, 0, NULL) == WORK_UNSUPPORTED);
	t.profile.unsupported[1]    = false;
	t.profile.binding_supported = false;
	CHECK(compare(c, s, "unsupported binding", &t, 0, NULL) == WORK_UNSUPPORTED);
}

static void regions(Comparison *c, Counts *s)
{
	Case t = regions_case(4, true);
	row(c, s, "regions", &t, 2, 6, 2, NULL);
}

static void coverage(Comparison *c, Counts *s)
{
	/* Each of three cells may be inherited, clobbered or guaranteed.
	 * Vary the requested region, old-value alias, event and exit roots. */
	Case base               = start(2, 3);
	base.program.version[0] = (RefVersion){.name = 1, .extent = 3, .imported = true, .entry = {8, 7, 6}};
	base.program.version[1] = (RefVersion){.name = 2, .extent = 3, .parent = 1};
	read_one(&base, 3, 1, 4);
	event(&base, 3, 'r');
	for (unsigned variant = 0; variant < 27 * 8 * 8; ++variant) {
		Case t = base;

		RefProgram *p        = &t.program;
		unsigned    possible = 0, guaranteed = 0;
		for (unsigned c = 0, code = variant / 64; c < 3; ++c, code /= 3) {
			if (code % 3)
				possible |= 1u << c;
			if (code % 3 == 2)
				guaranteed |= 1u << c;
			if (variant & 8)
				t.binding.cell[2][c] = t.binding.cell[1][(c + 1) % 3];
		}
		literal(&t, 1, 2, possible, 42);
		p->op[0].step.write[0].guaranteed = guaranteed;
		if (variant & 16)
			event(&t, 1, 'w');
		if (variant & 32)
			output(&t, 1, 2, 7);
		p->op[1].step.function  = REF_MAXIMUM;
		p->op[1].step.record[0] = (RefRecord){.nreads = 2, .read = {{2, variant & 7}, {1, 1}}};
		event(&t, 2, 'm');
		compare(c, s, "coverage", &t, variant, NULL);
	}
}

static void wrong_class(Probe p)
{
	CHECK(p.c->answers.minimum == 2);
	p.plan->batches[0].batch_class++;
	CHECK(!matches_classes(&p.c->input, p.plan));
	++*p.faults;
}

static void mixed_classes(Probe p)
{
	CHECK(p.c->answers.minimum == 3);
	p.plan->batches[0].count = 2;
	p.plan->batches[1]       = p.plan->batches[2];
	p.plan->batch_count      = 2;
	fault(p, REF_UNSUPPORTED);
}

static void missing_break(Probe p)
{
	CHECK(p.plan->batch_count == 2);
	p.plan->batches[0].count = 3;
	p.plan->batch_count      = 1;
	fault(p, REF_BAD_CUT);
}

static Case events(int versions, const char *classes)
{
	Case t = start(versions, strlen(classes));
	for (int i = 0; classes[i]; ++i) {
		event(&t, i + 1, i + 1);
		t.program.op[i].batch_class = classes[i];
	}
	return t;
}

static void boundaries(Comparison *c, Counts *s)
{
	Case t = events(0, "EBE");
	compare(c, s, "unordered A B A", &t, 0, wrong_class);
	before(&t, 1, 2);
	before(&t, 2, 3);
	compare(c, s, "ordered A B A", &t, 0, mixed_classes);
	t.program.op[1].batch_class = 'E';
	t.program.op[0].after       = true;
	t.profile.capacity          = 3;
	compare(c, s, "required gap", &t, 0, missing_break);
}

static void profiles(Comparison *c, Counts *s)
{
	Case t                        = events(1, "EE");
	t.program.version[0].imported = true;

	RefOperation *op  = t.program.op + 1;
	op->step.function = REF_MAXIMUM;
	op->step.nrecords = 4;
	for (int i = 0; i < 4; ++i)
		op->step.record[i] = (RefRecord){.ordinal = i, .nreads = 1, .read = {{1, 1}}};
	/* Cross product of all internal gaps, both external breaks,
	 * class compatibility, carry and capacity, with two legal orders. */
	for (unsigned variant = 0; variant < 8 * 4 * 2 * 2 * 6; ++variant) {
		op->splits         = variant & 7;
		op->before         = (variant & 8) != 0;
		op->after          = (variant & 16) != 0;
		op->batch_class    = (variant & 32) ? 'X' : 'E';
		t.profile.carry    = (variant & 64) != 0;
		t.profile.capacity = variant / 128;
		compare(c, s, "batch profiles", &t, variant, NULL);
	}
	/* Match the oracle's largest order and partition set. */
	for (int i = 3; i <= 5; ++i) {
		t.program.op[i - 1].step = (RefStep){.name = i, .nrecords = 1};
		event(&t, i, i);
	}
	t.program.nops  = 5;
	op->batch_class = 'E';
	op->before = op->after = false;
	op->splits             = 7;
	t.profile.capacity     = 8;
	compare(c, s, "120 orders and all masks", &t, 0, NULL);
	for (int policy = 0; policy < WORK_POLICIES; ++policy)
		CHECK(c->answers.partitions == 120 * 128 && c->choice[policy].order->minimum == 1);
	t.profile.capacity = 2;
	compare(c, s, "full eight records at capacity two", &t, 0, NULL);
	for (int policy = 0; policy < WORK_POLICIES; ++policy)
		CHECK(c->answers.partitions == 120 * 34 && c->choice[policy].order->minimum == 4);
}

/* One class, four named outputs and six records. The two maxima read
 * disjoint inputs. Only the order and then the available gaps change. */
static void capacity(Comparison *c, Counts *s)
{
	Case t               = start(5, 4);
	t.profile.capacity   = 3;
	t.program.version[4] = (RefVersion){.name = 5, .extent = 4, .imported = true, .entry = {2, 3, 1, 4}};
	for (int id = 1; id <= 4; ++id) {
		literal(&t, id, id, 1, id);
		output(&t, id, id, 1);
		if (id > 2) {
			RefStep *s  = &t.program.op[id - 1].step;
			s->function = REF_MAXIMUM;
			s->nrecords = 2;
			for (int r = 0; r < 2; ++r)
				s->record[r] = (RefRecord){.ordinal = r, .nreads = 1, .read = {{5, 1u << (2 * (id - 3) + r)}}};
		}
	}
	/* 24 all-singleton partitions, 3 * 20 with one joined pair,
	 * 16 with two mixed-size pairs. No triple fits. */
	row(c, s, "capacity free", &t, 24, 100, 2, NULL);
	for (int i = 1; i < 4; ++i)
		before(&t, i, i + 1);
	row(c, s, "capacity fixed", &t, 1, 3, 3, NULL);
	t.program.op[2].splits = t.program.op[3].splits = 1;
	row(c, s, "capacity fixed split", &t, 1, 24, 2, NULL);
}

static void aba(const Comparison *c)
{
	const char *expected[] = {"123", "213", "132", "132"};
	bool        free_order = c->answers.minimum == 2;
	if (free_order) {
		CHECK(partition_verdict(c, "123", "123", 3) == REF_NONMINIMAL);
		CHECK(partition_verdict(c, "123", "213", 1) == REF_OK);
		CHECK(partition_verdict(c, "123", "132", 2) == REF_OK);
	}
	if (c->input.profile.capacity == 1) {
		const work_policy_stats *select = &c->choice[WORK_SELECT].stats;
		CHECK(!select->steps && !select->trials && !select->allocations);
	}
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(!strcmp(c->choice[i].partition.names, expected[free_order ? i : WORK_STABLE]));
}

/* Three distinct observations with classes A B A. Check both equally
 * cheap neighbours independently of the policy's chosen order. */
static void alternating(Comparison *c, Counts *s)
{
	Case t               = events(1, "ABA");
	t.program.version[0] = (RefVersion){.name = 1, .extent = 3, .imported = true, .entry = {7, 9, 11}};
	for (int i = 1; i <= 3; ++i)
		read_one(&t, i, 1, 1u << (i - 1));
	output(&t, 1, 1, 1);
	row(c, s, "A B A unordered", &t, 6, 10, 2, aba);
	t.profile.capacity = 1;
	row(c, s, "A B A capacity one", &t, 6, 6, 3, aba);
	t.profile.capacity = 2;
	before(&t, 1, 2);
	before(&t, 2, 3);
	row(c, s, "A B A strict", &t, 1, 1, 3, aba);
}

/* All ordered equality patterns. Renumbering the used keys in increasing
 * order gives exactly one word using every digit from 0 to its maximum.
 * The reference independently enumerates every order and cut mask. */
static void class_words(Comparison *c, Counts *s)
{
	unsigned cases = 0;
	for (int n = 0; n <= REF_OPS; ++n) {
		int writes = n < REF_OUTPUTS ? n : REF_OUTPUTS;

		Case t                        = start(writes + 1, n);
		t.program.version[0].imported = true;
		t.program.version[0].entry[0] = 7;
		unsigned words                = 1;
		for (int id = 1; id <= n; ++id) {
			words *= n;
			if (id <= writes) {
				literal(&t, id, id + 1, 1, id);
				output(&t, id, id + 1, 1);
			}
			read_one(&t, id, 1, 1);
			event(&t, id, id);
			t.program.op[id - 1].step.record[0].label = 100 + id;
		}
		for (unsigned word = 0; word < words; ++word) {
			unsigned digits = word, used = 0, sizes[REF_OPS] = {0};
			for (int i = 0; i < n; ++i) {
				unsigned key = digits % n;
				digits /= n;
				t.program.op[i].batch_class = key;
				used |= 1u << key;
				++sizes[key];
			}
			if (used & (used + 1))
				continue;
			for (unsigned capacity = 1; capacity <= (unsigned)(n ? n : 1); ++capacity) {
				unsigned variant   = ++cases;
				t.profile.capacity = capacity;
				compare(c, s, "free class words", &t, variant, NULL);
				int bound = 0;
				for (int key = 0; key < n; ++key)
					bound += (sizes[key] + capacity - 1) / capacity;
				CHECK(c->answers.minimum == bound && c->answers.safe == c->answers.logical);
				const Choice *grouped = &c->choice[WORK_BY_CLASS];
				CHECK(grouped->order->minimum == bound);
				CHECK(c->choice[WORK_SELECT].order->minimum == bound && !c->choice[WORK_SELECT].stats.trials);
				if (grouped->stats.committed) {
					size_t pos = 0;
					for (int key = 0; key < n; ++key)
						for (int i = 0; i < n; ++i)
							if (t.program.op[i].batch_class == key)
								CHECK(grouped->order->trace.run[pos++].step.name == i + 1);
				}
			}
		}
	}
	CHECK(cases == 3052);
}

static void interactions(Comparison *c, Counts *s)
{
	const Choice     *group = &c->choice[WORK_BY_CLASS], *select = &c->choice[WORK_SELECT];
	const RefAnswers *a = &c->answers;
	Case              t = events(0, "ABAB");
	compare(c, s, "disjoint swaps", &t, 0, NULL);
	const char    *orders[] = {"1234", "2134", "1243", "2143", "1324"};
	const int      costs[]  = {4, 3, 3, 4, 2};
	const unsigned cuts[]   = {7, 5, 5, 7, 2};
	for (size_t i = 0; i < sizeof(costs) / sizeof(*costs); ++i) {
		const RefOrder *o = find_order(a, "12345", orders[i]);
		CHECK(o && o->safe && o->minimum == costs[i]);
		CHECK(ref_check(a, &o->trace, cuts[i]) == (costs[i] == 2 ? REF_OK : REF_NONMINIMAL));
	}
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(!strcmp(c->choice[i].partition.names, orders[i == WORK_STABLE ? 0 : 4]));

	/* B | B A B | B. The two outside operations carry their own breaks.
	 * Facing outwards they allow both joins. Facing inwards they force
	 * two cuts. The crossing arcs permit every middle permutation. */
	t = events(0, "BBABB");
	before(&t, 1, 4);
	before(&t, 3, 5);
	t.program.op[0].before = t.program.op[4].after = true;
	compare(c, s, "open edges", &t, 0, NULL);
	const char *start_order = "12345", *middle = "13245";
	CHECK(find_order(a, "12345", start_order)->minimum == 3 && find_order(a, "12345", middle)->minimum == 4);
	CHECK(!group->stats.regions && !strcmp(group->partition.names, start_order));
	t.program.op[0].before = t.program.op[4].after = false;
	t.program.op[0].after = t.program.op[4].before = true;
	compare(c, s, "forced edges", &t, 0, NULL);
	CHECK(find_order(a, "12345", start_order)->minimum == 5 && find_order(a, "12345", middle)->minimum == 4);
	CHECK(group->stats.regions == 1 && group->stats.committed == 5 && !strcmp(group->partition.names, middle));
	CHECK(select->stats.trials == 4 && select->stats.saved == 1);

	/* No internal edge, equal values. Moving the writer ahead of the
	 * reader is legal only on separate storage. Even a possible clobber
	 * invalidates the old source. */
	t                             = start(2, 3);
	t.program.version[0].imported = true;
	t.program.version[0].entry[0] = 7;
	read_one(&t, 1, 1, 1);
	literal(&t, 2, 2, 1, 7);
	output(&t, 1, 2, 1);
	for (int i = 0; i < 3; ++i) {
		event(&t, i + 1, i + 1);
		t.program.op[i].batch_class = "BAB"[i];
	}
	compare(c, s, "distinct destination", &t, 0, NULL);
	CHECK(partition_verdict(c, "123", "213", 1) == REF_OK);
	CHECK(group->stats.committed == 3 && group->order->trace.run[0].step.name == 2);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	for (unsigned variant = 0; variant < 2; ++variant) {
		t.program.noutputs                       = 1 - variant;
		t.program.op[1].step.write[0].guaranteed = 1 - variant;
		compare(c, s, "shared destination", &t, variant, NULL);
		CHECK(!c->edges && a->logical == 6 && a->safe == 3);
		CHECK(partition_verdict(c, "123", "213", 1) == REF_UNSAFE);
		CHECK(partition_verdict(c, "123", "132", 2) == REF_OK);
		CHECK(!group->stats.regions && group->stats.destinations == 1 && group->order->minimum == 3);
		CHECK(select->stats.trials == 2 && !select->stats.regions && select->order->minimum == 2);
	}
}

static void single_exchange(const Comparison *c)
{
	const work_policy_stats *select = &c->choice[WORK_SELECT].stats;
	CHECK(select->trials == 1 && !select->allocations);
}

/* Two live steps are necessary and sufficient for an ordering gain. */
static void one_break(Comparison *c, Counts *s)
{
	Case t                 = events(0, "EE");
	t.program.op[1].before = true;
	row(c, s, "one break", &t, 2, 3, 1, single_exchange);
}

/* Either exchange removes one break. Only 3 2 1 puts both outside. */
static void two_breaks(Comparison *c, Counts *s)
{
	Case t                = events(0, "EEE");
	t.profile.capacity    = 3;
	t.program.op[0].after = t.program.op[2].before = true;
	row(c, s, "two breaks", &t, 6, 13, 1, NULL);
}

static work_diagnostic invalid_edit(Comparison *c, Counts *s, const char *title, Case *t, const Case *base)
{
	compare(c, s, title, t, 0, NULL);
	CHECK(c->answers.verdict == REF_INVALID);
	*t = *base;
	return c->choice[WORK_STABLE].diagnostic;
}

static void errors(Comparison *c, Counts *s)
{
	Case        t           = writers_case();
	RefProgram *p           = &t.program;
	t.program.op[2].nevents = t.program.op[3].nevents = 0;

	const Case      base = t;
	work_diagnostic d;
	read_one(&t, 1, 2, 1);
	before(&t, 2, 1);
	before(&t, 3, 1);
	before(&t, 1, 2);
	before(&t, 1, 3);
	d = invalid_edit(c, s, "mixed dead cycle", &t, &base);
	CHECK(d.status == WORK_CYCLE && d.first == 1 && d.second == 2);
	before(&t, 1, 3);
	before(&t, 3, 1);
	before(&t, 1, 2);
	d = invalid_edit(c, s, "combined cycle", &t, &base);
	CHECK(d.status == WORK_CYCLE && d.reasons == (WORK_DATA | WORK_ORDER));
	p->op[2].step = (RefStep){.name = 3, .nrecords = 1};
	before(&t, 3, 2);
	before(&t, 2, 3);
	before(&t, 2, 1);
	d = invalid_edit(c, s, "downstream blocked name", &t, &base);
	CHECK(d.status == WORK_CYCLE && d.first == 2 && d.second == 3);
	read_one(&t, 1, 2, 1);
	read_one(&t, 2, 1, 1);
	d = invalid_edit(c, s, "dead data cycle", &t, &base);
	CHECK(d.status == WORK_CYCLE && d.reasons == WORK_DATA);
	before(&t, 1, 1);
	invalid_edit(c, s, "dead self edge", &t, &base);
	before(&t, 0, 1);
	invalid_edit(c, s, "order endpoint", &t, &base);
	p->version[1].parent = 1;
	p->version[0].parent = 2;
	invalid_edit(c, s, "parent cycle", &t, &base);
	p->version[1].parent = 1;
	p->version[1].extent = 2;
	invalid_edit(c, s, "parent extent", &t, &base);
	p->version[0].parent = 6;
	invalid_edit(c, s, "missing parent", &t, &base);
	p->op[0].step.name = 2;
	invalid_edit(c, s, "duplicate operation", &t, &base);
	p->version[0].name = 2;
	invalid_edit(c, s, "duplicate version", &t, &base);
	output(&t, 1, 1, 1);
	output(&t, 1, 2, 1);
	invalid_edit(c, s, "duplicate output", &t, &base);
	p->op[0].step.nwrites = 0;
	invalid_edit(c, s, "missing writes", &t, &base);
	p->version[0].imported = true;
	invalid_edit(c, s, "write into import", &t, &base);
	literal(&t, 2, 1, 1, 0);
	p->op[1].step.write[1].guaranteed = 0;
	before(&t, 1, 2);
	invalid_edit(c, s, "ordered overlapping possible writes", &t, &base);
	p->version[0].extent              = 2;
	p->op[0].step.write[0].guaranteed = 3;
	invalid_edit(c, s, "guarantee outside write", &t, &base);
	p->op[0].step.write[0].possible = 3;
	invalid_edit(c, s, "write outside extent", &t, &base);
	read_one(&t, 3, 1, 2);
	invalid_edit(c, s, "dead read outside extent", &t, &base);
	p->version[0].extent = 2;
	output(&t, 1, 1, 3);
	invalid_edit(c, s, "exit gap", &t, &base);
	read_one(&t, 3, 3, 1);
	invalid_edit(c, s, "undeclared version", &t, &base);
	p->op[3].step.nrecords = 0;
	invalid_edit(c, s, "missing record", &t, &base);
	p->op[2].step.record[0].ordinal = 1;
	invalid_edit(c, s, "wrong ordinal", &t, &base);
	p->op[0].splits = 1;
	invalid_edit(c, s, "split after last record", &t, &base);
	p->op[0].step.function = REF_MAXIMUM;
	invalid_edit(c, s, "empty maximum", &t, &base);
	p->op[0].step.function      = (RefFunction)42;
	t.profile.binding_supported = false;
	invalid_edit(c, s, "invalid before unsupported", &t, &base);
}

static void substitute(Probe p)
{
	p.plan->outputs[0].reads[0] = p.plan->outputs[1].reads[0];
	fault(p, REF_WRONG_TRACE);
}

static void storage(Comparison *c, Counts *s)
{
	Case t               = start(1, 0);
	t.program.version[0] = (RefVersion){.name = 1, .imported = true, .extent = 2, .entry = {7, 7}};
	output(&t, 7, 1, 1);
	t.binding.cell[1][1].allocation = 0;
	compare(c, s, "entry only", &t, 0, NULL);
	for (int policy = 0; policy < WORK_POLICIES; ++policy)
		CHECK(!c->choice[policy].order->trace.nsteps && c->sources == 1);
	output(&t, 8, 1, 2);
	CHECK(compare(c, s, "unbound entry", &t, 0, NULL) == WORK_UNSAFE);
	t.binding.cell[1][1] = t.binding.cell[1][0];
	CHECK(compare(c, s, "equal entry collision", &t, 0, NULL) == WORK_UNSAFE);
	work_diagnostic collision = c->choice[WORK_STABLE].diagnostic;
	CHECK(collision.first == 1 && collision.second == 1 && !strcmp(collision.message, "incompatible storage claims"));
	t.binding.cell[1][1].offset = 1;
	compare(c, s, "equal entry substitution", &t, 0, substitute);

	t                           = start(1, 1);
	t.program.version[0].extent = 2;
	literal(&t, 1, 1, 3, 2);
	event(&t, 1, 1);
	t.binding.cell[1][1] = t.binding.cell[1][0];
	CHECK(compare(c, s, "simultaneous writes", &t, 0, NULL) == WORK_UNSAFE);
	t.program.op[0].step.write[0].guaranteed = 1;
	CHECK(compare(c, s, "simultaneous clobber", &t, 0, NULL) == WORK_UNSAFE);
	t.binding.cell[1][1].allocation = 0;
	CHECK(compare(c, s, "unbound clobber", &t, 0, NULL) == WORK_UNSAFE);
	t.binding.cell[1][1].allocation = 2;
	output(&t, 1, 1, 1);
	compare(c, s, "partial guarantee", &t, 0, NULL);
	CHECK(c->sources == 2);
}

static void combinations(Comparison *c, Counts *s)
{
	/* A third writer aliases both existing writers. Probe interacting
	 * decisions, terminal claims and read-before-write within one step. */
	Case        base = writers_case();
	RefProgram *p    = &base.program;
	p->nversions     = 3;
	p->version[2]    = (RefVersion){.name = 3, .extent = 1};
	p->nops          = 5;
	p->op[4].step    = (RefStep){.name = 5, .nrecords = 1};
	literal(&base, 5, 3, 1, 3);
	base.binding.cell[3][0] = base.binding.cell[1][0];
	for (unsigned variant = 0; variant < 4096; ++variant) {
		Case t = base;
		if (variant & 1)
			output(&t, 1, 3, 1);
		else
			event(&t, 5, 5);
		if (variant & 2)
			read_one(&t, 5, 1, 1);
		if (variant & 4)
			read_one(&t, 4, 3, 1);
		if (variant & 8)
			event(&t, 2, 2);
		const RefPair pairs[] = {{1, 2}, {2, 3}, {1, 4}, {4, 3}, {3, 5}, {5, 2}, {5, 4}, {2, 5}};
		for (int k = 0; k < 8; ++k)
			if (variant & (16u << k))
				before(&t, pairs[k].first, pairs[k].second);
		compare(c, s, "three writers", &t, variant, NULL);
		/* Keep 1 before 2 while reversing the inner 2 before 3 trial.
		 * Adding 4 -> 3 exhausts both inner directions, then the
		 * outer alternative and its descendants. Pin the last witness. */
		if (variant == 14)
			CHECK(!strcmp(c->choice[WORK_STABLE].partition.names, "13542"));
		if (variant == (14 | 128)) {
			work_diagnostic d = c->choice[WORK_STABLE].diagnostic;
			CHECK(d.status == WORK_UNSAFE && d.first == 3 && d.second == 1 && !strcmp(d.message, "cyclic storage constraints"));
		}
	}
}

static void report(const char *title, const unsigned t[])
{
	printf("%-20s gain=%u tie=%u loss=%u class_gain=%u class_tie=%u batches=%u/%u/%u/%u/%u invalid=%u unsafe=%u unsupported=%u "
	       "vs_exchange=%u/%u/%u searches=%u/%u/%u/%u\n",
	title, t[GAIN], t[TIE], t[LOSS], t[CLASS_GAIN], t[CLASS_TIE],
	t[STABLE], t[ADJACENT], t[GROUPED], t[SELECTED], t[MINIMUM],
	t[INVALID], t[UNSAFE], t[UNSUPPORTED], t[BETTER], t[EQUAL], t[WORSE],
	t[DIRECT], t[EXCHANGE], t[MERGE], t[BOTH]);
}

static void family(Comparison *c, Counts *s, const char *title, void (*run)(Comparison *, Counts *))
{
	Counts group = {0};
	run(c, &group);
	report(title, group.total);
	for (int i = 0; i < COLUMNS; ++i)
		s->total[i] += group.total[i];
	for (int i = 0; i < WORK_POLICIES; ++i)
		s->faults[i] += group.faults[i];
	s->layouts += group.layouts;
}

int main(void)
{
	Comparison *c = malloc(sizeof(*c));
	CHECK(c);
	Counts          counts = {0};
	const unsigned *t      = counts.total;
	puts("Work comparisons, batches = stable / adjacent / class / select / global minimum");
	puts("Select vs_exchange = gains / ties / losses, searches = none / exchange / merge / both");
	family(c, &counts, "replacement", replacement);
	family(c, &counts, "effects", effects);
	family(c, &counts, "partial", partial);
	family(c, &counts, "possible", possible);
	family(c, &counts, "writers", reuse);
	family(c, &counts, "repeated", repeated);
	family(c, &counts, "regions", regions);
	family(c, &counts, "coverage", coverage);
	family(c, &counts, "boundaries", boundaries);
	family(c, &counts, "profiles and bounds", profiles);
	family(c, &counts, "errors", errors);
	family(c, &counts, "storage", storage);
	family(c, &counts, "three writers", combinations);
	report("original total", t);
	printf("Original declaration permutations %u, detected plan faults %u per policy\n", counts.layouts, counts.faults[WORK_STABLE]);
	CHECK(t[INVALID] == 2792 && t[UNSAFE] == 1662 && t[UNSUPPORTED] == 412);
	CHECK(t[GAIN] == 154 && t[TIE] == 1991 && !t[LOSS] && counts.layouts == 341);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(counts.faults[i] == 16);
	CHECK(t[STABLE] == 6013 && t[ADJACENT] == t[MINIMUM] && t[MINIMUM] == 5859);
	CHECK(t[GROUPED] == 6012 && t[CLASS_GAIN] == 1 && t[CLASS_TIE] == 2144);
	CHECK(t[SELECTED] == 5859 && !t[BETTER] && t[EQUAL] == 2145 && !t[WORSE]);
	CHECK(t[DIRECT] == 1130 && t[EXCHANGE] == 1014 && t[MERGE] == 1 && !t[BOTH]);
	counts = (Counts){0};
	family(c, &counts, "capacity", capacity);
	family(c, &counts, "one break", one_break);
	family(c, &counts, "two breaks", two_breaks);
	report("new total", t);
	CHECK(t[GAIN] == 35 && t[TIE] == 50 && !t[LOSS]);
	CHECK(t[ADJACENT] == t[MINIMUM] + 7 && counts.layouts == 80);
	counts = (Counts){0};
	family(c, &counts, "storage choices", storage_choices);
	CHECK(t[UNSAFE] == 24 && t[GAIN] == 2 && t[TIE] == 6);
	CHECK(t[ADJACENT] == 23 && t[MINIMUM] == 22);
	family(c, &counts, "A B A", alternating);
	family(c, &counts, "interacting moves", interactions);
	counts = (Counts){0};
	family(c, &counts, "free class words", class_words);
	CHECK(t[BETTER] == 604 && t[EQUAL] == 2448 && !t[WORSE]);
	CHECK(t[DIRECT] == 770 && t[MERGE] == 2282);
	check_grouping(c);
	free(c);
	check_large();
	return EXIT_SUCCESS;
}
