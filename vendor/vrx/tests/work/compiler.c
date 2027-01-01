#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Copy only declarations into the compiler's representation. No expected
 * source, step, trace or schedule is available to the plan executor. */
typedef struct {
	work_program   program;
	work_operation ops[REF_OPS];
	Function       fn[REF_OPS];
	Payload        payload[REF_OPS][REF_RECORDS];
	work_record    records[REF_OPS][REF_RECORDS];
	work_read      reads[REF_OPS][REF_RECORDS][REF_READS];
	work_write     writes[REF_OPS][REF_WRITES];
	work_output    outputs[REF_OUTPUTS];
	work_version   versions[REF_VERSIONS];
	unsigned       entry[REF_VERSIONS][REF_CELLS];
	RefEffect      events[REF_OPS][REF_EVENTS];
	work_pair      pairs[REF_OPS * REF_OPS];
	size_t         cells[1 << REF_CELLS][REF_CELLS];
	work_region    sets[1 << REF_CELLS];
	work_support   support[REF_OPS + 1];
} Input;

static Input             input;
static RefAnswers        answers;
static work_plan         plan;
static work_diagnostic   diagnostic;
static const char       *label;
static unsigned          variant, faults[WORK_POLICIES], layouts;
static work_policy       policy;
static work_policy_stats stats[WORK_POLICIES];
static const char *const policy_name[] = {"stable", "adjacent", "class", "select"};
static unsigned          classified;

/* The answers and chosen orders belong to just one input. Each policy
 * gets fresh mutable declarations and one plan for fault injection. */
typedef struct {
	const RefOrder *order;
	unsigned        cuts;
	size_t          batches;
} Choice;

static Choice chosen[WORK_POLICIES];

typedef struct {
	const Case     *test;
	unsigned        next;
	work_diagnostic original;
} Comparison;

typedef struct {
	unsigned gain, tie, loss, invalid, unsafe, unsupported;
	size_t   stable, adjacent, grouped, minimum;
	unsigned grouped_gain, grouped_tie;
	size_t   selected;
	unsigned better, equal, worse;
	unsigned direct, exchange, merge, both;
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

static Counts counts;

void failed(int line, const char *file, const char *test)
{
	fprintf(stderr, "%s:%d: %s (%s, variant %u, %s)\n", file, line, test, label, variant,
	policy_name[policy]);
	fprintf(stderr, "reference=%d %s logical=%d safe=%d partitions=%d min=%d\n",
	answers.verdict, answers.error ? answers.error : "", answers.logical, answers.safe, answers.partitions, answers.minimum);
	fprintf(stderr, "compiler=%d %s (%zu,%zu) reasons=%u steps=%zu batches=%zu\n",
	diagnostic.status, diagnostic.message ? diagnostic.message : "", diagnostic.first, diagnostic.second, diagnostic.reasons, plan.step_count, plan.batch_count);
	exit(EXIT_FAILURE);
}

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
	const Input *in = ctx;
	CHECK(op->id <= REF_OPS);
	CHECK(!(classified & (1u << op->id)));
	classified |= 1u << op->id;
	return in->support[op->id];
}

static void translate(const Case *test)
{
	const RefProgram *p  = &test->program;
	Input            *in = &input;
	*in                  = (Input){0};
	in->program          = (work_program){in->versions, p->nversions, in->ops, p->nops, in->outputs, p->noutputs, in->pairs, p->npairs, valid};
	for (int bits = 0; bits < 1 << REF_CELLS; ++bits) {
		work_region *set = in->sets + bits;
		set->cells       = in->cells[bits];
		for (int c = 0; c < REF_CELLS; ++c)
			if (bits & (1 << c))
				in->cells[bits][set->count++] = c;
	}
	for (int v = 0; v < p->nversions; ++v) {
		const RefVersion *src = p->version + v;
		memcpy(in->entry[v], src->entry, sizeof(src->entry));
		in->versions[v] = (work_version){src->name, src->extent, src->parent, src->imported, in->entry[v]};
	}
	for (int i = 0; i < p->nops; ++i) {
		const RefOperation *a = p->op + i;
		const RefStep      *s = &a->step;
		in->fn[i].kind        = s->function;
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

static const RefOrder *find_order(const unsigned char ids[], size_t count)
{
	for (int i = 0; i < answers.logical; ++i) {
		const RefTrace *t = &answers.order[i].trace;
		size_t          j = 0;
		while (j < count && j < (size_t)t->nsteps && ids[j] == t->run[j].step.name)
			++j;
		if (j == count && j == (size_t)t->nsteps)
			return answers.order + i;
	}
	return NULL;
}

static const RefOrder *matching_order(void)
{
	unsigned char ids[REF_OPS];
	CHECK(plan.step_count <= REF_OPS);
	for (size_t i = 0; i < plan.step_count; ++i)
		ids[i] = plan.steps[i].operation->id;
	return find_order(ids, plan.step_count);
}

/* Query only exhaustive answers. Missing orders violate precedence,
 * negative minima have no safe, supported partition. */
static void check_choice(const RefOrder *order)
{
	const RefOrder *stable = chosen[WORK_STABLE].order;
	if (policy == WORK_SELECT) {
		Choice exchange = chosen[WORK_ADJACENT], group = chosen[WORK_BY_CLASS];
		Choice expected = group.batches <= exchange.batches ? group : exchange;
		CHECK(order == expected.order && chosen[policy].cuts == expected.cuts);
		counts.selected += plan.batch_count;
		counts.better += plan.batch_count < exchange.batches;
		counts.equal += plan.batch_count == exchange.batches;
		counts.worse += plan.batch_count > exchange.batches;
		bool trials = stats[policy].trials != 0, merge = stats[policy].regions != 0;
		counts.direct += !trials && !merge;
		counts.exchange += trials && !merge;
		counts.merge += !trials && merge;
		counts.both += trials && merge;
		return;
	}
	if (policy == WORK_BY_CLASS) {
		CHECK(order == stable || order->minimum < stable->minimum);
		CHECK((order == stable) == !stats[policy].committed);
		CHECK(stats[policy].saved == (size_t)(stable->minimum - order->minimum));
		counts.grouped_gain += order != stable;
		counts.grouped_tie += order == stable;
		counts.grouped += order->minimum;
		return;
	}
	const RefOrder *best              = stable;
	unsigned char   original[REF_OPS] = {0};
	for (size_t i = 0; i < plan.step_count; ++i)
		original[i] = stable->trace.run[i].step.name;
	for (size_t i = 1; i < plan.step_count; ++i) {
		unsigned char ids[REF_OPS];
		memcpy(ids, original, sizeof(ids));
		ids[i - 1]            = original[i];
		ids[i]                = original[i - 1];
		const RefOrder *other = find_order(ids, plan.step_count);
		if (other && other->minimum >= 0 && other->minimum < best->minimum)
			best = other;
	}
	CHECK(order == best);
	counts.gain += order->minimum < stable->minimum;
	counts.tie += order->minimum == stable->minimum;
	counts.loss += order->minimum > stable->minimum;
	counts.stable += stable->minimum;
	counts.adjacent += order->minimum;
	counts.minimum += answers.minimum;
}

static unsigned reasons(work_id a, work_id b)
{
	for (size_t i = 0; i < plan.dependency_count; ++i) {
		work_dependency d = plan.dependencies[i];
		if (d.pair.before == a && d.pair.after == b)
			return d.reasons;
	}
	return 0;
}

/* A must precede B exactly when it occurs earlier in every logical
 * order, including orders unsafe for this binding. Compare these sets
 * with the graph's ancestors in the submitted topological order. */
static bool matches_dependencies(void)
{
	unsigned required[REF_OPS + 1] = {0}, ancestors[REF_OPS + 1] = {0}, live = 0;
	for (size_t i = 0; i < plan.step_count; ++i)
		live |= 1u << plan.steps[i].operation->id;
	for (int i = 0; i < answers.logical; ++i) {
		const RefTrace *trace   = &answers.order[i].trace;
		unsigned        earlier = 0;
		for (int j = 0; j < trace->nsteps; ++j) {
			int id       = trace->run[j].step.name;
			required[id] = i ? (required[id] & earlier) : earlier;
			earlier |= 1u << id;
		}
		if (earlier != live)
			return false;
	}
	unsigned previous = 0;
	for (size_t i = 0; i < plan.dependency_count; ++i) {
		work_dependency d = plan.dependencies[i];
		work_id         a = d.pair.before, b = d.pair.after;
		if (a > REF_OPS || b > REF_OPS || !(live & (1u << a)) || !(live & (1u << b)))
			return false;
		unsigned key = a * (REF_OPS + 1) + b;
		if (key <= previous || !d.reasons || (d.reasons & ~(WORK_DATA | WORK_ORDER)))
			return false;
		previous = key;
	}
	for (size_t i = 0; i < plan.step_count; ++i) {
		work_id b = plan.steps[i].operation->id;
		for (int a = 1; a <= REF_OPS; ++a)
			if (reasons(a, b))
				ancestors[b] |= ancestors[a] | (1u << a);
		if (ancestors[b] != required[b])
			return false;
	}
	return true;
}

static bool matches_classes(void)
{
	size_t b = 0, pos = 0;
	for (size_t i = 0; i < plan.step_count; ++i) {
		const work_operation *op = plan.steps[i].operation;
		for (size_t r = 0; r < op->record_count; ++r) {
			CHECK(b < plan.batch_count);
			work_batch batch = plan.batches[b];
			if (batch.batch_class != input.support[op->id].batch_class)
				return false;
			if (++pos == batch.first + batch.count)
				++b;
		}
	}
	return b == plan.batch_count;
}

static Comparison begin(const char *title, const Case *test)
{
	label = title;
	ref_enumerate(&test->program, &test->binding, &test->profile, &answers);
	CHECK(answers.verdict != REF_LIMIT);
	return (Comparison){.test = test};
}

static void compile_case(const Case *test)
{
	work_free(&plan);
	translate(test);
	work_binding      binding = {locate, &test->binding};
	const RefProfile *p       = &test->profile;
	work_profile      profile = {p->capacity, p->carry, p->binding_supported, classify, &input};
	classified                = 0;
	diagnostic                = compile_comparison(&input.program, binding, profile, policy, &stats[policy], &plan);
	if (diagnostic.status == WORK_OK) {
		unsigned live = 0;
		for (size_t i = 0; i < plan.step_count; ++i)
			live |= 1u << plan.steps[i].operation->id;
		CHECK(classified == live);
	}
}

Fixed compile_fixed(const Case *test, unsigned number)
{
	policy  = WORK_ADJACENT;
	variant = number;
	begin("fixed order grouping", test);
	compile_case(test);
	CHECK(answers.logical == 1 && answers.safe == 1);
	if (answers.verdict == REF_OK) {
		CHECK(diagnostic.status == WORK_OK && matches_classes());
		CHECK(matches_storage(&plan, &test->binding, answers.order));
		CHECK(matches_dependencies());
	} else {
		CHECK(answers.verdict == REF_UNSUPPORTED && diagnostic.status == WORK_UNSUPPORTED);
		CHECK(!plan.steps && !plan.sources && !plan.batches && !plan.outputs && !plan.dependencies);
	}
	return (Fixed){&input.program, &plan, &answers, diagnostic};
}

static bool next_plan(Comparison *c)
{
	if (c->next == WORK_POLICIES)
		return false;
	policy = c->next++;
	compile_case(c->test);
	if (policy == WORK_STABLE)
		c->original = diagnostic;
	else {
		CHECK(c->original.status == diagnostic.status && c->original.reasons == diagnostic.reasons);
		CHECK(c->original.first == diagnostic.first && c->original.second == diagnostic.second);
		if (diagnostic.status != WORK_OK)
			CHECK(diagnostic.message && !strcmp(c->original.message, diagnostic.message));
	}
	if (answers.verdict != REF_OK) {
		CHECK(diagnostic.message && !plan.steps && !plan.sources && !plan.dependencies && !plan.outputs && !plan.batches);
		CHECK(!plan.step_count && !plan.source_count && !plan.dependency_count && !plan.output_count && !plan.batch_count);
		switch (answers.verdict) {
		case REF_INVALID:
			CHECK(diagnostic.status == WORK_INVALID || diagnostic.status == WORK_CYCLE);
			counts.invalid += policy == WORK_STABLE;
			break;
		case REF_UNSAFE:
			CHECK(diagnostic.status == WORK_UNSAFE);
			counts.unsafe += policy == WORK_STABLE;
			break;
		case REF_UNSUPPORTED:
			CHECK(diagnostic.status == WORK_UNSUPPORTED);
			counts.unsupported += policy == WORK_STABLE;
			break;
		default:
			CHECK(false);
		}
		return true;
	}
	CHECK(diagnostic.status == WORK_OK);
	CHECK(matches_classes());
	Replay     actual  = execute(&plan);
	RefVerdict verdict = ref_check(&answers, &actual.trace, actual.cuts);
	CHECK(!actual.stale);
	const RefOrder *order = matching_order();
	CHECK(order && matches_storage(&plan, &c->test->binding, order));
	CHECK(matches_dependencies());
	CHECK(order->minimum >= 0 && plan.batch_count == (size_t)order->minimum);
	CHECK(actual.cuts == latest_cuts(order));
	CHECK(verdict == (order->minimum == answers.minimum ? REF_OK : REF_NONMINIMAL));
	chosen[policy] = (Choice){order, actual.cuts, plan.batch_count};
	if (policy != WORK_STABLE)
		check_choice(order);
	return true;
}

static void compare(const char *title, const Case *test)
{
	Comparison c = begin(title, test);
	while (next_plan(&c)) {
		/* All checks are common to the family. */
	}
}

/* Fixed names and cut positions identify a partition across permutations. */
static unsigned long signature(void)
{
	unsigned long value = chosen[policy].cuts;
	for (size_t i = 0; i < plan.step_count; ++i)
		value = value * 8 + plan.steps[i].operation->id;
	return value;
}

static void fault(RefVerdict expected)
{
	Replay actual = execute(&plan);
	CHECK(ref_check(&answers, &actual.trace, actual.cuts) == expected);
	++faults[policy];
}

static Case start(int versions, int operations)
{
	Case t              = {.profile = {.capacity = 2, .carry = true, .binding_supported = true}};
	t.program.nversions = versions;
	t.program.nops      = operations;
	for (int i = 0; i < versions; ++i) {
		t.program.version[i] = (RefVersion){.name = i + 1, .extent = 1};
		for (int c = 0; c < REF_CELLS; ++c)
			t.binding.cell[i + 1][c] = (RefLocation){i + 1, c};
	}
	for (int i = 0; i < operations; ++i)
		t.program.op[i].step = (RefStep){.name = i + 1, .nrecords = 1};
	return t;
}

static void literal(Case *t, int id, int v, unsigned region, unsigned value)
{
	RefOperation *op       = t->program.op + id - 1;
	op->batch_class        = 'W';
	RefStep *s             = &op->step;
	s->write[s->nwrites++] = (RefWrite){v, region, region};
	s->parameter[0]        = value;
}

static void event(Case *t, int id, int kind)
{
	RefOperation *op         = t->program.op + id - 1;
	op->batch_class          = 'E';
	op->event[op->nevents++] = (RefEffect){kind, true};
}

static void read_one(Case *t, int id, int v, unsigned region)
{
	RefStep *s   = &t->program.op[id - 1].step;
	s->function  = REF_ADD;
	s->record[0] = (RefRecord){.nreads = 1, .read = {{v, region}}};
}

static void output(Case *t, int id, int v, unsigned region)
{
	t->program.output[t->program.noutputs++] = (RefOutput){id, {v, region}};
}

static void before(Case *t, int a, int b)
{
	t->program.pair[t->program.npairs++] = (RefPair){a, b};
}

/* Compare every declaration permutation at fixed names. Frames assembled
 * by different workers reduce to exactly these operation permutations. */
static void permute(const char *title, Case *t, int at, const unsigned long expected[])
{
	RefProgram *p = &t->program;
	if (at == p->nops) {
		++variant;
		for (Comparison c = begin(title, t); next_plan(&c);)
			CHECK(signature() == expected[policy]);
		++layouts;
		return;
	}
	for (int i = at; i < p->nops; ++i) {
		RefOperation saved = p->op[i];
		p->op[i]           = p->op[at];
		p->op[at]          = saved;
		permute(title, t, at + 1, expected);
		p->op[at] = p->op[i];
		p->op[i]  = saved;
	}
}

static void row(const char *title, const Case *test, int safe, int partitions, int minimum)
{
	variant = 0;
	unsigned long expected[WORK_POLICIES];
	for (Comparison c = begin(title, test); next_plan(&c);) {
		CHECK(answers.safe == safe && answers.partitions == partitions && answers.minimum == minimum);
		expected[policy] = signature();
		printf("%-26s %-8s order=", title, policy_name[policy]);
		for (size_t i = 0; i < plan.step_count; ++i)
			printf("%zu", plan.steps[i].operation->id);
		printf(" cuts=%u batches=%zu order_min=%d global_min=%d\n", chosen[policy].cuts, plan.batch_count, chosen[policy].order->minimum, minimum);
	}
	Case        t = *test;
	RefProgram *p = &t.program;
	for (int i = 0; i < p->nversions; ++i)
		p->version[i] = test->program.version[p->nversions - i - 1];
	for (int i = 0; i < p->noutputs; ++i)
		p->output[i] = test->program.output[p->noutputs - i - 1];
	for (int i = 0; i < p->npairs; ++i)
		p->pair[i] = test->program.pair[p->npairs - i - 1];
	for (int i = 0; i < p->nops; ++i)
		for (int j = 0; j < p->op[i].step.nwrites; ++j)
			p->op[i].step.write[j] = test->program.op[i].step.write[p->op[i].step.nwrites - j - 1];
	permute(title, &t, 0, expected);
	variant = 0;
	work_free(&plan);
}

static void replacement(void)
{
	Case        t          = start(2, 3);
	RefProgram *p          = &t.program;
	p->version[0].imported = true;
	p->version[0].entry[0] = 7;
	read_one(&t, 1, 1, 1);
	event(&t, 1, 's');
	literal(&t, 2, 2, 1, 9);
	read_one(&t, 3, 2, 1);
	event(&t, 3, 's');
	output(&t, 1, 2, 1);
	before(&t, 1, 3);
	row("replacement separate", &t, 2, 3, 2);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	row("replacement shared", &t, 1, 1, 3);

	/* Swapping the first two steps preserves the exit, both payloads
	 * and the requested versions. The actual first read gets B's tag. */
	p->version[0].entry[0] = 9;
	for (Comparison c = begin("equal replacement", &t); next_plan(&c);) {
		work_step saved             = plan.steps[0];
		plan.steps[0]               = plan.steps[1];
		plan.steps[1]               = saved;
		plan.batches[0].batch_class = 'W';
		plan.batches[1].batch_class = 'E';
		CHECK(matches_classes());
		Replay wrong = execute(&plan);
		CHECK(wrong.stale && wrong.trace.run[1].read[0][0][0].writer == 2);
		CHECK(wrong.trace.event[0].value == 9 && wrong.trace.output[0].cell[0].value == 9);
		fault(REF_WRONG_TRACE);
	}
	before(&t, 2, 1);
	t.profile.binding_supported = false;
	compare("unsafe before unsupported", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
	t.profile.binding_supported = true;
	p->noutputs = p->op[0].nevents = p->op[2].nevents = 0;
	t.profile.capacity                                = 0;
	for (Comparison c = begin("no roots", &t); next_plan(&c);)
		CHECK(!plan.step_count && !plan.source_count && !plan.batch_count);
}

static void effects(void)
{
	Case t = start(2, 3);
	literal(&t, 1, 1, 1, 4);
	event(&t, 1, 'o');
	literal(&t, 2, 2, 1, 1);
	read_one(&t, 2, 1, 1);
	event(&t, 3, 'c');
	t.program.op[0].event[0].payload = t.program.op[2].event[0].payload = false;
	before(&t, 2, 3);
	before(&t, 1, 2);
	row("dead reader", &t, 1, 2, 1);
	t.program.op[1].before = t.program.op[1].after = true;
	t.profile.unsupported[2]                       = true;
	for (Comparison c = begin("dead breaks and capabilities", &t); next_plan(&c);) {
		CHECK(reasons(1, 3) == WORK_ORDER && plan.dependency_count == 1 && plan.batch_count == 1);
		plan.dependency_count = 0;
		CHECK(!matches_dependencies());
		++faults[policy];
		plan.dependency_count = 1;
		work_step saved       = plan.steps[0];
		plan.steps[0]         = plan.steps[1];
		plan.steps[1]         = saved;
		fault(REF_WRONG_TRACE);
	}
	t.program.npairs = 1;
	for (Comparison c = begin("data only through dead work", &t); next_plan(&c);) {
		CHECK(!plan.dependency_count && answers.logical == 2);
		work_step saved = plan.steps[0];
		plan.steps[0]   = plan.steps[1];
		plan.steps[1]   = saved;
		/* Positive control. A distinct legal order has the same cuts.
		 * The unread definition moves with its writer to instant four. */
		plan.sources[0].first = plan.sources[0].last = 4;
		Replay alternate                             = execute(&plan);
		CHECK(ref_check(&answers, &alternate.trace, alternate.cuts) == REF_OK);
		CHECK(matches_storage(&plan, &t.binding, matching_order()));
	}
	t.program.npairs         = 2;
	t.profile.unsupported[2] = false;
	t.program.op[1].before = t.program.op[1].after = false;
	output(&t, 8, 2, 1);
	row("live reader", &t, 1, 1, 3);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	before(&t, 1, 2);
	for (Comparison c = begin("read then replace in one step", &t); next_plan(&c);)
		CHECK(reasons(1, 2) == (WORK_DATA | WORK_ORDER) && plan.dependency_count == 2);
	output(&t, 7, 1, 1);
	compare("overlapping exports", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
}

static Case partial_replacement(void)
{
	Case        t        = start(2, 5);
	RefProgram *p        = &t.program;
	p->version[0].extent = p->version[1].extent = 3;
	p->version[1].parent                        = 1;
	literal(&t, 1, 1, 3, 4);
	p->op[0].step.parameter[1] = 5;
	literal(&t, 2, 1, 4, 0);
	p->op[1].step.parameter[2] = 6;
	literal(&t, 3, 2, 6, 0);
	p->op[2].step.parameter[1] = 8;
	p->op[2].step.parameter[2] = 9;
	read_one(&t, 4, 1, 2);
	event(&t, 4, 'r');
	read_one(&t, 5, 2, 1);
	event(&t, 5, 'l');
	output(&t, 1, 2, 7);
	return t;
}

static void partial(void)
{
	Case t = partial_replacement();
	row("partial separate", &t, 8, 22, 2);
	for (int c = 0; c < 3; ++c)
		t.binding.cell[2][c] = t.binding.cell[1][c];
	row("partial shared", &t, 3, 5, 3);
	for (Comparison c = begin("inherited selection", &t); next_plan(&c);) {
		CHECK(reasons(1, 5) == WORK_DATA && !reasons(3, 5));
		const RefOrder *o = chosen[policy].order;
		plan.sources[0].last--;
		CHECK(!matches_storage(&plan, &t.binding, o));
		++faults[policy];
		plan.sources[0].last++;
		plan.sources[0].location.offset++;
		CHECK(!matches_storage(&plan, &t.binding, o));
		++faults[policy];
		plan.sources[0].location.offset--;
		/* A different named request reaching exactly the same memory. */
		input.reads[4][0][0].version = 1;
		fault(REF_WRONG_TRACE);
	}
}

static void possible(void)
{
	Case t                        = start(3, 2);
	t.program.version[0].imported = true;
	t.program.version[0].entry[0] = 3;
	t.program.version[1].parent   = 1;
	literal(&t, 1, 2, 1, 0);
	t.program.op[0].step.write[0].guaranteed = 0;
	event(&t, 1, 't');
	literal(&t, 2, 3, 1, 0);
	read_one(&t, 2, 1, 1);
	output(&t, 1, 3, 1);
	row("possible separate", &t, 2, 2, 2);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	row("possible shared", &t, 1, 1, 2);
	read_one(&t, 2, 2, 1);
	compare("may-write hides parent", &t);
	CHECK(diagnostic.status == WORK_INVALID);
	t.program.noutputs = 0;
	compare("dead undefined read", &t);
	CHECK(diagnostic.status == WORK_INVALID);
}

static Case writers(void)
{
	Case t = start(2, 4);
	for (int i = 1; i <= 2; ++i) {
		literal(&t, i, i, 1, i);
		read_one(&t, i + 2, i, 1);
		event(&t, i + 2, 'e');
	}
	t.binding.cell[2][0] = t.binding.cell[1][0];
	return t;
}

static void reuse(void)
{
	Case t = writers();
	row("writers shared", &t, 2, 2, 4);
	t.binding.cell[2][0].allocation = 2;
	row("writers separate", &t, 6, 18, 2);
	t = writers();
	for (int i = 1; i <= 2; ++i) {
		t.program.npairs = 0;
		before(&t, i, 3 - i);
		for (Comparison c = begin("forced writer direction", &t); next_plan(&c);)
			CHECK(answers.safe == 1 && plan.steps[0].operation->id == (work_id)i);
	}

	/* Name Q first so that the minimum-ready policy actively opposes
	 * the P -> D -> Q requirement. D always reads P, with no live result. */
	t             = writers();
	RefProgram *p = &t.program;
	p->nops       = 5;
	p->op[4].step = (RefStep){.name = 5, .nrecords = 1};
	read_one(&t, 5, 2, 1);
	before(&t, 5, 1);
	before(&t, 2, 5);
	for (Comparison c = begin("P -> D -> Q", &t); next_plan(&c);) {
		CHECK(answers.safe == 1 && plan.step_count == 4 && reasons(2, 1) == WORK_ORDER);
		CHECK(plan.steps[0].operation->id == 2);
	}
	--p->npairs;
	for (Comparison c = begin("only D -> Q, read retained", &t); next_plan(&c);)
		CHECK(answers.safe == 2 && answers.partitions == 2 && !reasons(2, 1));
	/* Choosing Q first after culling is legal. Declaring Q -> P before
	 * culling closes Q -> P -(data)-> D -> Q. Force each direction by
	 * ordering the first writer before the other writer's live reader. */
	before(&t, 1, 2);
	compare("mixed cycle through omitted D", &t);
	CHECK(diagnostic.status == WORK_CYCLE);
	--p->npairs;
	for (int i = 1; i <= 2; ++i) {
		before(&t, i, 5 - i);
		for (Comparison c = begin("D -> Q plus live reader constraint", &t); next_plan(&c);)
			CHECK(answers.safe == 1 && plan.steps[0].operation->id == (work_id)i);
		--p->npairs;
	}
	/* With the original names again, the lower version's reader must
	 * follow writer 2. Choosing version 1 first forces a retry. */
	t = writers();
	before(&t, 2, 3);
	for (Comparison c = begin("backtrack on reader constraint", &t); next_plan(&c);)
		CHECK(answers.safe == 1 && plan.steps[0].operation->id == 2);
	before(&t, 1, 4);
	compare("both directions cyclic", &t);
	CHECK(answers.logical > 0 && diagnostic.status == WORK_UNSAFE);
	t                           = writers();
	t.program.version[1].parent = 1;
	before(&t, 2, 1);
	for (Comparison c = begin("ancestry alone supplies no ordering", &t); next_plan(&c);)
		CHECK(answers.safe == 1 && plan.steps[0].operation->id == 2);
}

/* Query the exhaustive trace for a named order. The policy's own trace
 * and actual cuts were decoded and checked separately by compare(). */
static RefVerdict partition_verdict(const char *names, const char *order, unsigned cuts)
{
	unsigned char ids[REF_OPS];
	size_t        n = strlen(order);
	CHECK(n <= REF_OPS);
	for (size_t i = 0; i < n; ++i) {
		const char *op = strchr(names, order[i]);
		CHECK(op);
		ids[i] = op - names + 1;
	}
	const RefOrder *o = find_order(ids, n);
	CHECK(o);
	return ref_check(&answers, &o->trace, cuts);
}

/* Number distinct offsets in one allocation by first occurrence in
 * the live cell list. Renaming locations never adds a binding. */
static BindingResult measure_binding(StorageExample example, Case *t, RefLocation *cells[], const char *offsets,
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
	for (Comparison c = begin(example.names, t); next_plan(&c);)
		if (answers.verdict == REF_OK)
			CHECK(plan.source_count == strlen(offsets));
	result.minimum = answers.minimum;
	CHECK(result.minimum == expected_minimum);
	RefVerdict paired = partition_verdict(example.names, example.paired, paired_cuts);
	CHECK(paired == (result.minimum == 2 ? REF_OK : REF_UNSAFE));
	if (expected_minimum < 0) {
		CHECK(answers.verdict == REF_UNSAFE && !answers.safe && !answers.partitions);
		return result;
	}
	CHECK(answers.verdict == REF_OK);
	Choice retained = chosen[WORK_ADJACENT];
	result.retained = (int)retained.batches;
	CHECK(result.retained == expected_retained && result.retained >= result.minimum);

	/* The shared partition remains legal with separate storage, but
	 * becomes nonminimal. Record a witness for the actual minimum. */
	RefVerdict shared = partition_verdict(example.names, example.shared, example.shared_cuts);
	CHECK(shared == (paired == REF_OK ? REF_NONMINIMAL : REF_OK));
	result.witness = paired == REF_OK ? example.paired : example.shared;
	result.cuts    = paired == REF_OK ? paired_cuts : example.shared_cuts;
	printf("%s offsets=%s retained=%d order=", example.names, offsets, result.retained);
	for (int j = 0; j < retained.order->trace.nsteps; ++j)
		putchar(example.names[retained.order->trace.run[j].step.name - 1]);
	printf(" cuts=%u minimum=%d witness=%s cuts=%u\n",
	retained.cuts, result.minimum, result.witness, result.cuts);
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

static void storage_choices(void)
{
	StorageExample two  = {"PQAB", "PQAB", "PAQB", 7};
	Case           t    = writers();
	RefLocation   *pq[] = {&t.binding.cell[1][0], &t.binding.cell[2][0]};
	BindingResult  writers_result[2];
	writers_result[0] = measure_binding(two, &t, pq, "00", 4, 4);
	variant           = 1;
	writers_result[1] = measure_binding(two, &t, pq, "01", 2, 2);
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
		t                    = partial_replacement();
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
			variant      = i;
			int minimum  = bindings[i].minimum;
			int retained = late && minimum == 2 ? 3 : minimum;
			results[i]   = measure_binding(patch, &t, cells, bindings[i].offsets, minimum, retained);
		}
		budgets(patch.names, results, count, 4, (int[]){-1, -1, 3, 2}, (int[]){-1, -1, 3, late ? 3 : 2});
	}
	variant = 0;
}

static void repeated(void)
{
	Case t               = start(2, 1);
	t.program.version[0] = (RefVersion){.name = 1, .extent = 2, .imported = true, .entry = {4, 8}};
	literal(&t, 1, 2, 1, 0);
	event(&t, 1, 'm');
	output(&t, 1, 2, 1);
	RefOperation *op  = t.program.op;
	op->step.function = REF_MAXIMUM;
	op->step.nrecords = 3;
	for (int i = 0; i < 3; ++i)
		op->step.record[i] = (RefRecord){i, 41, i, 99, 1, {{1, i == 2 ? 2u : 1u}}};
	op->splits = 3;
	row("repeated", &t, 1, 3, 2);
	for (Comparison c = begin("split record metadata", &t); next_plan(&c);) {
		input.payload[0][2].local = 0;
		fault(REF_WRONG_TRACE);
		input.payload[0][2].local   = 2;
		input.records[0][1].ordinal = 0;
		fault(REF_WRONG_TRACE);
		input.records[0][1].ordinal = 1;
		/* Lose the repeated middle record but still read 4 and 8. */
		work_record shortened[]   = {input.records[0][0], input.records[0][2]};
		input.ops[0].records      = shortened;
		input.ops[0].record_count = 2;
		plan.steps[0].read_count  = 2;
		plan.steps[0].reads[1]    = plan.steps[0].reads[2];
		plan.batches[0].count     = 2;
		plan.batch_count          = 1;
		CHECK(execute(&plan).trace.output[0].cell[0].value == 8);
		fault(REF_WRONG_TRACE);
	}
	for (Comparison c = begin("duplicate event at split", &t); next_plan(&c);) {
		input.ops[0].event_count = 2;
		input.events[0][1]       = input.events[0][0];
		fault(REF_WRONG_TRACE);
		input.ops[0].event_count = 1;
		plan.batches[0].count    = 3;
		plan.batch_count         = 1;
		fault(REF_UNSUPPORTED);
	}
	op->splits = 1;
	for (Comparison c = begin("only first gap allowed", &t); next_plan(&c);) {
		CHECK(plan.batch_count == 2 && plan.batches[0].count == 1);
		plan.batches[0].count = 2;
		plan.batches[1].first = 2;
		plan.batches[1].count = 1;
		fault(REF_BAD_CUT);
	}
	op->splits = 0;
	compare("no permission", &t);
	CHECK(diagnostic.status == WORK_UNSUPPORTED);
	op->splits      = 3;
	t.profile.carry = false;
	compare("no snapshot", &t);
	CHECK(diagnostic.status == WORK_UNSUPPORTED);
	t.profile.capacity = 3;
	for (Comparison c = begin("capacity compensates", &t); next_plan(&c);)
		CHECK(plan.batch_count == 1);
	t.profile.unsupported[1] = true;
	compare("unsupported function", &t);
	CHECK(diagnostic.status == WORK_UNSUPPORTED);
	t.profile.unsupported[1]    = false;
	t.profile.binding_supported = false;
	compare("unsupported binding", &t);
	CHECK(diagnostic.status == WORK_UNSUPPORTED);
}

static void regions(void)
{
	Case        t = start(4, 4);
	RefProgram *p = &t.program;
	for (int i = 0; i < 3; ++i) {
		p->version[i].extent = 4;
		p->version[i].parent = i;
	}
	literal(&t, 1, 1, 1, 2);
	literal(&t, 1, 1, 4, 2);
	p->op[0].step.parameter[2] = 7;
	literal(&t, 2, 1, 2, 0);
	p->op[1].step.parameter[1] = 5;
	literal(&t, 3, 2, 8, 0);
	literal(&t, 3, 3, 8, 0);
	p->op[2].step.write[1].guaranteed = 0;
	literal(&t, 4, 4, 1, 0);
	event(&t, 4, 'a');
	event(&t, 4, 'b');
	p->op[3].batch_class    = 'W';
	p->op[3].step.function  = REF_MAXIMUM;
	p->op[3].step.record[0] = (RefRecord){.nreads = 3, .read = {{3, 7}, {3, 5}, {3, 5}}};
	output(&t, 19, 4, 1);
	output(&t, 15, 4, 1);
	t.binding.cell[2][3].allocation = t.binding.cell[3][3].allocation = 0;
	row("regions", &t, 2, 6, 2);
}

static void coverage(void)
{
	/* Each of three cells may be inherited, clobbered or guaranteed.
	 * Vary the requested region, old-value alias, event and exit roots. */
	for (variant = 0; variant < 27 * 8 * 8; ++variant) {
		Case        t     = start(2, 3);
		RefProgram *p     = &t.program;
		p->version[0]     = (RefVersion){.name = 1, .extent = 3, .imported = true, .entry = {8, 7, 6}};
		p->version[1]     = (RefVersion){.name = 2, .extent = 3, .parent = 1};
		unsigned possible = 0, guaranteed = 0;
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
		read_one(&t, 3, 1, 4);
		event(&t, 3, 'r');
		compare("coverage", &t);
	}
	variant = 0;
}

static void boundaries(void)
{
	Case t = start(0, 3);
	for (int i = 1; i <= 3; ++i)
		event(&t, i, i);
	t.program.op[1].batch_class = 'B';
	for (Comparison c = begin("unordered A B A", &t); next_plan(&c);) {
		CHECK(answers.minimum == 2);
		plan.batches[0].batch_class++;
		CHECK(!matches_classes());
		++faults[policy];
	}
	before(&t, 1, 2);
	before(&t, 2, 3);
	for (Comparison c = begin("ordered A B A", &t); next_plan(&c);) {
		CHECK(answers.minimum == 3);
		plan.batches[0].count = 2;
		plan.batches[1]       = plan.batches[2];
		plan.batch_count      = 2;
		fault(REF_UNSUPPORTED);
	}
	t.program.op[1].batch_class = 'E';
	t.program.op[0].after       = true;
	t.profile.capacity          = 3;
	for (Comparison c = begin("required gap", &t); next_plan(&c);) {
		CHECK(plan.batch_count == 2);
		plan.batches[0].count = 3;
		plan.batch_count      = 1;
		fault(REF_BAD_CUT);
	}
}

static void profiles(void)
{
	Case t                        = start(1, 2);
	t.program.version[0].imported = true;
	event(&t, 1, 1);
	event(&t, 2, 2);
	RefOperation *op  = t.program.op + 1;
	op->step.function = REF_MAXIMUM;
	op->step.nrecords = 4;
	for (int i = 0; i < 4; ++i)
		op->step.record[i] = (RefRecord){.ordinal = i, .nreads = 1, .read = {{1, 1}}};
	/* Cross product of all internal gaps, both external breaks,
	 * class compatibility, carry and capacity, with two legal orders. */
	for (variant = 0; variant < 8 * 4 * 2 * 2 * 6; ++variant) {
		op->splits         = variant & 7;
		op->before         = (variant & 8) != 0;
		op->after          = (variant & 16) != 0;
		op->batch_class    = (variant & 32) ? 'X' : 'E';
		t.profile.carry    = (variant & 64) != 0;
		t.profile.capacity = variant / 128;
		compare("batch profiles", &t);
	}
	variant = 0;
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
	for (Comparison c = begin("120 orders and all masks", &t); next_plan(&c);)
		CHECK(answers.partitions == 120 * 128 && plan.batch_count == 1);
	t.profile.capacity = 2;
	for (Comparison c = begin("full eight records at capacity two", &t); next_plan(&c);)
		CHECK(answers.partitions == 120 * 34 && plan.batch_count == 4);
}

/* One class, four named outputs and six records. The two maxima read
 * disjoint inputs. Only the order and then the available gaps change. */
static void capacity(void)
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
	row("capacity free", &t, 24, 100, 2);
	for (int i = 1; i < 4; ++i)
		before(&t, i, i + 1);
	row("capacity fixed", &t, 1, 3, 3);
	t.program.op[2].splits = t.program.op[3].splits = 1;
	row("capacity fixed split", &t, 1, 24, 2);
}

/* Three distinct observations with classes A B A. Check both equally
 * cheap neighbours independently of the policy's chosen order. */
static void alternating(void)
{
	Case t               = start(1, 3);
	t.program.version[0] = (RefVersion){.name = 1, .extent = 3, .imported = true, .entry = {7, 9, 11}};
	for (int i = 1; i <= 3; ++i) {
		read_one(&t, i, 1, 1u << (i - 1));
		event(&t, i, i);
		t.program.op[i - 1].batch_class = i == 2 ? 'B' : 'A';
	}
	output(&t, 1, 1, 1);
	const unsigned char expected[][3] = {{1, 2, 3}, {2, 1, 3}, {1, 3, 2}, {1, 3, 2}};
	row("A B A unordered", &t, 6, 10, 2);
	CHECK(partition_verdict("123", "123", 3) == REF_NONMINIMAL);
	CHECK(partition_verdict("123", "213", 1) == REF_OK);
	CHECK(partition_verdict("123", "132", 2) == REF_OK);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(chosen[i].order == find_order(expected[i], 3));

	t.profile.capacity = 1;
	row("A B A capacity one", &t, 6, 6, 3);
	CHECK(!stats[WORK_SELECT].steps && !stats[WORK_SELECT].trials && !stats[WORK_SELECT].allocations);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(chosen[i].order == find_order(expected[WORK_STABLE], 3));

	t.profile.capacity = 2;
	before(&t, 1, 2);
	before(&t, 2, 3);
	row("A B A strict", &t, 1, 1, 3);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(chosen[i].order == find_order(expected[WORK_STABLE], 3));
}

/* All ordered equality patterns. Renumbering the used keys in increasing
 * order gives exactly one word using every digit from 0 to its maximum.
 * The reference independently enumerates every order and cut mask. */
static void class_words(void)
{
	unsigned cases = 0;
	for (int n = 0; n <= REF_OPS; ++n) {
		int  writes                   = n < REF_OUTPUTS ? n : REF_OUTPUTS;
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
				variant            = ++cases;
				t.profile.capacity = capacity;
				compare("free class words", &t);
				int bound = 0;
				for (int key = 0; key < n; ++key)
					bound += (sizes[key] + capacity - 1) / capacity;
				CHECK(answers.minimum == bound && answers.safe == answers.logical);
				Choice grouped = chosen[WORK_BY_CLASS];
				CHECK(grouped.batches == (size_t)bound);
				CHECK(chosen[WORK_SELECT].batches == (size_t)bound && !stats[WORK_SELECT].trials);
				if (stats[WORK_BY_CLASS].committed) {
					size_t pos = 0;
					for (int key = 0; key < n; ++key)
						for (int i = 0; i < n; ++i)
							if (t.program.op[i].batch_class == key)
								CHECK(grouped.order->trace.run[pos++].step.name == i + 1);
				}
			}
		}
	}
	CHECK(cases == 3052);
	variant = 0;
}

static void interactions(void)
{
	Case t = start(0, 4);
	for (int i = 0; i < 4; ++i) {
		event(&t, i + 1, i + 1);
		t.program.op[i].batch_class = "ABAB"[i];
	}
	compare("disjoint swaps", &t);
	const unsigned char orders[][4] = {{1, 2, 3, 4}, {2, 1, 3, 4}, {1, 2, 4, 3}, {2, 1, 4, 3}, {1, 3, 2, 4}};
	const int           costs[]     = {4, 3, 3, 4, 2};
	const unsigned      cuts[]      = {7, 5, 5, 7, 2};
	for (size_t i = 0; i < sizeof(costs) / sizeof(*costs); ++i) {
		const RefOrder *o = find_order(orders[i], 4);
		CHECK(o && o->safe && o->minimum == costs[i]);
		CHECK(ref_check(&answers, &o->trace, cuts[i]) == (costs[i] == 2 ? REF_OK : REF_NONMINIMAL));
	}
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(chosen[i].order == find_order(orders[i == WORK_STABLE ? 0 : 4], 4));

	/* B | B A B | B. The two outside operations carry their own breaks.
	 * Facing outwards they allow both joins. Facing inwards they force
	 * two cuts. The crossing arcs permit every middle permutation. */
	t = start(0, 5);
	for (int i = 0; i < 5; ++i) {
		event(&t, i + 1, i + 1);
		t.program.op[i].batch_class = "BBABB"[i];
	}
	before(&t, 1, 4);
	before(&t, 3, 5);
	t.program.op[0].before = t.program.op[4].after = true;
	compare("open edges", &t);
	const unsigned char start_order[] = {1, 2, 3, 4, 5}, middle[] = {1, 3, 2, 4, 5};
	CHECK(find_order(start_order, 5)->minimum == 3 && find_order(middle, 5)->minimum == 4);
	CHECK(!stats[WORK_BY_CLASS].regions && chosen[WORK_BY_CLASS].order == find_order(start_order, 5));
	t.program.op[0].before = t.program.op[4].after = false;
	t.program.op[0].after = t.program.op[4].before = true;
	compare("forced edges", &t);
	CHECK(find_order(start_order, 5)->minimum == 5 && find_order(middle, 5)->minimum == 4);
	CHECK(stats[WORK_BY_CLASS].regions == 1 && stats[WORK_BY_CLASS].committed == 5 && chosen[WORK_BY_CLASS].order == find_order(middle, 5));
	CHECK(stats[WORK_SELECT].trials == 4 && stats[WORK_SELECT].saved == 1);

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
	compare("distinct destination", &t);
	CHECK(partition_verdict("123", "213", 1) == REF_OK);
	CHECK(stats[WORK_BY_CLASS].committed == 3 && chosen[WORK_BY_CLASS].order->trace.run[0].step.name == 2);
	t.binding.cell[2][0] = t.binding.cell[1][0];
	for (variant = 0; variant < 2; ++variant) {
		t.program.noutputs                       = 1 - variant;
		t.program.op[1].step.write[0].guaranteed = 1 - variant;
		for (Comparison c = begin("shared destination", &t); next_plan(&c);)
			CHECK(!plan.dependency_count && answers.logical == 6 && answers.safe == 3);
		CHECK(partition_verdict("123", "213", 1) == REF_UNSAFE);
		CHECK(partition_verdict("123", "132", 2) == REF_OK);
		CHECK(!stats[WORK_BY_CLASS].regions && stats[WORK_BY_CLASS].destinations == 1 && chosen[WORK_BY_CLASS].batches == 3);
		CHECK(stats[WORK_SELECT].trials == 2 && !stats[WORK_SELECT].regions && chosen[WORK_SELECT].batches == 2);
	}
	variant = 0;
}

/* Two live steps are necessary and sufficient for an ordering gain. */
static void one_break(void)
{
	Case t = start(0, 2);
	event(&t, 1, 1);
	event(&t, 2, 2);
	t.program.op[1].before = true;
	row("one break", &t, 2, 3, 1);
	CHECK(stats[WORK_SELECT].trials == 1 && !stats[WORK_SELECT].allocations);
}

/* Either exchange removes one break. Only 3 2 1 puts both outside. */
static void two_breaks(void)
{
	Case t             = start(0, 3);
	t.profile.capacity = 3;
	for (int i = 1; i <= 3; ++i)
		event(&t, i, i);
	t.program.op[0].after = t.program.op[2].before = true;
	row("two breaks", &t, 6, 13, 1);
}

static void rejected(const char *title, Case *t)
{
	compare(title, t);
	CHECK(answers.verdict == REF_INVALID);
}

static void errors(void)
{
	Case        base = writers(), t = base;
	RefProgram *p           = &t.program;
	t.program.op[2].nevents = t.program.op[3].nevents = 0;
	base                                              = t;
	read_one(&t, 1, 2, 1);
	before(&t, 2, 1);
	before(&t, 3, 1);
	before(&t, 1, 2);
	before(&t, 1, 3);
	rejected("mixed dead cycle", &t);
	CHECK(diagnostic.status == WORK_CYCLE && diagnostic.first == 1 && diagnostic.second == 2);
	t = base;
	before(&t, 1, 3);
	before(&t, 3, 1);
	before(&t, 1, 2);
	rejected("combined cycle", &t);
	CHECK(diagnostic.status == WORK_CYCLE && diagnostic.reasons == (WORK_DATA | WORK_ORDER));
	t             = base;
	p->op[2].step = (RefStep){.name = 3, .nrecords = 1};
	before(&t, 3, 2);
	before(&t, 2, 3);
	before(&t, 2, 1);
	rejected("downstream blocked name", &t);
	CHECK(diagnostic.status == WORK_CYCLE && diagnostic.first == 2 && diagnostic.second == 3);
	t = base;
	read_one(&t, 1, 2, 1);
	read_one(&t, 2, 1, 1);
	rejected("dead data cycle", &t);
	CHECK(diagnostic.status == WORK_CYCLE && diagnostic.reasons == WORK_DATA);
	t = base;
	before(&t, 1, 1);
	rejected("dead self edge", &t);
	t = base;
	before(&t, 0, 1);
	rejected("order endpoint", &t);
	t                    = base;
	p->version[1].parent = 1;
	p->version[0].parent = 2;
	rejected("parent cycle", &t);
	t                    = base;
	p->version[1].parent = 1;
	p->version[1].extent = 2;
	rejected("parent extent", &t);
	t                    = base;
	p->version[0].parent = 6;
	rejected("missing parent", &t);
	t                  = base;
	p->op[0].step.name = 2;
	rejected("duplicate operation", &t);
	t                  = base;
	p->version[0].name = 2;
	rejected("duplicate version", &t);
	t = base;
	output(&t, 1, 1, 1);
	output(&t, 1, 2, 1);
	rejected("duplicate output", &t);
	t                     = base;
	p->op[0].step.nwrites = 0;
	rejected("missing writes", &t);
	t                      = base;
	p->version[0].imported = true;
	rejected("write into import", &t);
	t = base;
	literal(&t, 2, 1, 1, 0);
	p->op[1].step.write[1].guaranteed = 0;
	before(&t, 1, 2);
	rejected("ordered overlapping possible writes", &t);
	t                                 = base;
	p->version[0].extent              = 2;
	p->op[0].step.write[0].guaranteed = 3;
	rejected("guarantee outside write", &t);
	t                               = base;
	p->op[0].step.write[0].possible = 3;
	rejected("write outside extent", &t);
	t = base;
	read_one(&t, 3, 1, 2);
	rejected("dead read outside extent", &t);
	t                    = base;
	p->version[0].extent = 2;
	output(&t, 1, 1, 3);
	rejected("exit gap", &t);
	t = base;
	read_one(&t, 3, 3, 1);
	rejected("undeclared version", &t);
	t                      = base;
	p->op[3].step.nrecords = 0;
	rejected("missing record", &t);
	t                               = base;
	p->op[2].step.record[0].ordinal = 1;
	rejected("wrong ordinal", &t);
	t               = base;
	p->op[0].splits = 1;
	rejected("split after last record", &t);
	t                      = base;
	p->op[0].step.function = REF_MAXIMUM;
	rejected("empty maximum", &t);
	t                           = base;
	p->op[0].step.function      = (RefFunction)42;
	t.profile.binding_supported = false;
	rejected("invalid before unsupported", &t);
}

static void storage(void)
{
	Case t               = start(1, 0);
	t.program.version[0] = (RefVersion){.name = 1, .imported = true, .extent = 2, .entry = {7, 7}};
	output(&t, 7, 1, 1);
	t.binding.cell[1][1].allocation = 0;
	for (Comparison c = begin("entry only", &t); next_plan(&c);)
		CHECK(!plan.step_count && plan.source_count == 1);
	output(&t, 8, 1, 2);
	compare("unbound entry", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
	t.binding.cell[1][1] = t.binding.cell[1][0];
	compare("equal entry collision", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
	t.binding.cell[1][1].offset = 1;
	for (Comparison c = begin("equal entry substitution", &t); next_plan(&c);) {
		plan.outputs[0].reads[0] = plan.outputs[1].reads[0];
		fault(REF_WRONG_TRACE);
	}

	t                           = start(1, 1);
	t.program.version[0].extent = 2;
	literal(&t, 1, 1, 3, 2);
	event(&t, 1, 1);
	t.binding.cell[1][1] = t.binding.cell[1][0];
	compare("simultaneous writes", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
	t.program.op[0].step.write[0].guaranteed = 1;
	compare("simultaneous clobber", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
	t.binding.cell[1][1].allocation = 0;
	compare("unbound clobber", &t);
	CHECK(diagnostic.status == WORK_UNSAFE);
	t.binding.cell[1][1].allocation = 2;
	output(&t, 1, 1, 1);
	for (Comparison c = begin("partial guarantee", &t); next_plan(&c);)
		CHECK(plan.source_count == 2);
}

static void combinations(void)
{
	/* A third writer aliases both existing writers. Probe interacting
	 * decisions, terminal claims and read-before-write within one step. */
	for (variant = 0; variant < 4096; ++variant) {
		Case        t = writers();
		RefProgram *p = &t.program;
		p->nversions  = 3;
		p->version[2] = (RefVersion){.name = 3, .extent = 1};
		p->nops       = 5;
		p->op[4].step = (RefStep){.name = 5, .nrecords = 1};
		literal(&t, 5, 3, 1, 3);
		t.binding.cell[3][0] = t.binding.cell[1][0];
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
		compare("three writers", &t);
	}
	variant = 0;
}

static void report(const char *title, Counts before)
{
	printf("%-20s gain=%u tie=%u loss=%u class_gain=%u class_tie=%u batches=%zu/%zu/%zu/%zu/%zu invalid=%u unsafe=%u unsupported=%u "
	       "vs_exchange=%u/%u/%u searches=%u/%u/%u/%u\n",
	title, counts.gain - before.gain, counts.tie - before.tie, counts.loss - before.loss,
	counts.grouped_gain - before.grouped_gain, counts.grouped_tie - before.grouped_tie,
	counts.stable - before.stable, counts.adjacent - before.adjacent, counts.grouped - before.grouped, counts.selected - before.selected,
	counts.minimum - before.minimum, counts.invalid - before.invalid, counts.unsafe - before.unsafe, counts.unsupported - before.unsupported,
	counts.better - before.better, counts.equal - before.equal, counts.worse - before.worse,
	counts.direct - before.direct, counts.exchange - before.exchange, counts.merge - before.merge, counts.both - before.both);
}

static void family(const char *title, void (*run)(void))
{
	Counts before = counts;
	run();
	report(title, before);
}

int main(void)
{
	puts("Work comparisons, batches = stable / adjacent / class / select / global minimum");
	puts("Select vs_exchange = gains / ties / losses, searches = none / exchange / merge / both");
	family("replacement", replacement);
	family("effects", effects);
	family("partial", partial);
	family("possible", possible);
	family("writers", reuse);
	family("repeated", repeated);
	family("regions", regions);
	family("coverage", coverage);
	family("boundaries", boundaries);
	family("profiles and bounds", profiles);
	family("errors", errors);
	family("storage", storage);
	family("three writers", combinations);
	report("original total", (Counts){0});
	printf("Original declaration permutations %u, detected plan faults %u per policy\n", layouts, faults[WORK_STABLE]);
	CHECK(counts.invalid == 2792 && counts.unsafe == 1662 && counts.unsupported == 412);
	CHECK(counts.gain == 154 && counts.tie == 1991 && !counts.loss && layouts == 341);
	for (int i = 0; i < WORK_POLICIES; ++i)
		CHECK(faults[i] == 16);
	CHECK(counts.stable == 6013 && counts.adjacent == counts.minimum && counts.minimum == 5859);
	CHECK(counts.grouped == 6012 && counts.grouped_gain == 1 && counts.grouped_tie == 2144);
	CHECK(counts.selected == 5859 && !counts.better && counts.equal == 2145 && !counts.worse);
	CHECK(counts.direct == 1130 && counts.exchange == 1014 && counts.merge == 1 && !counts.both);
	Counts original = counts;
	family("capacity", capacity);
	family("one break", one_break);
	family("two breaks", two_breaks);
	report("new total", original);
	CHECK(counts.gain - original.gain == 35 && counts.tie - original.tie == 50 && !counts.loss);
	CHECK(counts.adjacent == counts.minimum + 7 && layouts == 341 + 80);
	Counts prior = counts;
	family("storage choices", storage_choices);
	CHECK(counts.unsafe - prior.unsafe == 24 && counts.gain - prior.gain == 2 && counts.tie - prior.tie == 6);
	CHECK(counts.adjacent - prior.adjacent == 23 && counts.minimum - prior.minimum == 22);
	family("A B A", alternating);
	family("interacting moves", interactions);
	prior = counts;
	family("free class words", class_words);
	CHECK(counts.better - prior.better == 604 && counts.equal - prior.equal == 2448 && !counts.worse);
	CHECK(counts.direct - prior.direct == 770 && counts.merge - prior.merge == 2282);
	check_grouping();
	work_free(&plan);
	label = "outside oracle bounds";
	check_large();
	return EXIT_SUCCESS;
}
