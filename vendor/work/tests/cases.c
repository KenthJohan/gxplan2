#include "reference.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Each group is deterministic and can be replayed by name. Letters in
 * expected orders denote stable names 1, 2, ... in the fixture's alphabet. */
static const char *executable, *group, *alphabet, *variant;
static int         permutation, workers;
static RefProgram  program;
static RefBinding  binding;
static RefProfile  profile;
static RefAnswers  answers, shuffled;
static unsigned    permutations, faults;

static void fail(int line, const char *condition)
{
	fprintf(stderr, "%s:%d: %s\nReplay: %s %s\n", __FILE__, line, condition, executable, group);
	fprintf(stderr, "%s, names=%s, permutation=%d worker layout=%d\n", variant, alphabet, permutation, workers);
	fprintf(stderr, "verdict=%d logical=%d safe=%d partitions=%d minimum=%d %s\n",
	answers.verdict, answers.logical, answers.safe, answers.partitions, answers.minimum,
	answers.error ? answers.error : "");
	exit(EXIT_FAILURE);
}

#define CHECK(test)                \
	do {                           \
		if (!(test))               \
			fail(__LINE__, #test); \
	} while (0)

static void start(const char *names)
{
	alphabet = names;
	variant  = group;
	program  = (RefProgram){0};
	binding  = (RefBinding){0};
	for (unsigned v = 1; v <= REF_VERSIONS; ++v)
		for (unsigned c = 0; c < REF_CELLS; ++c)
			binding.cell[v][c] = (RefLocation){v, c};
	profile = (RefProfile){.capacity = 2, .carry = true, .binding_supported = true};
}

static RefOperation *operation(int batch_class)
{
	int           i   = program.nops++;
	RefOperation *op  = &program.op[i];
	op->batch_class   = batch_class;
	op->step.name     = i + 1;
	op->step.nrecords = 1;
	return op;
}

static void read_one(RefOperation *op, int v, unsigned region)
{
	op->step.function          = REF_ADD;
	op->step.record[0].nreads  = 1;
	op->step.record[0].read[0] = (RefSelection){v, region};
}

static void write_cells(RefOperation *op, int v, unsigned region)
{
	op->step.write[op->step.nwrites++] = (RefWrite){v, region, region};
}

static void emit(RefOperation *op, int kind, bool payload)
{
	op->event[op->nevents++] = (RefEffect){kind, payload};
}

static void output(int name, int v, unsigned region)
{
	program.output[program.noutputs++] = (RefOutput){name, {v, region}};
}

static void before(int a, int b)
{
	program.pair[program.npairs++] = (RefPair){a, b};
}

static void check_cell(RefCell cell, int version, int index, int writer, unsigned value)
{
	CHECK(cell.version == version && cell.index == index && cell.writer == writer && cell.value == value);
}

static void life(const RefOrder *o, int version, int c, int begin, int end)
{
	RefLifetime l = o->life[version][c];
	CHECK(l.begin == begin && l.end == end);
}

static void event(const RefOrder *o, int i, int id, int kind, int payload)
{
	CHECK(i < o->trace.nevents);
	RefEvent e = o->trace.event[i];
	CHECK(e.op == id && e.ordinal == 0 && e.effect.kind == kind);
	CHECK(e.effect.payload == (payload >= 0));
	if (payload >= 0)
		CHECK(e.value == (unsigned)payload);
}

static const RefOrder *order(const char *names)
{
	for (int i = 0; i < answers.logical; ++i) {
		const RefOrder *o = &answers.order[i];
		const RefTrace *t = &o->trace;
		if (strlen(names) != (size_t)t->nsteps)
			continue;
		int j = 0;
		while (j < t->nsteps && alphabet[t->run[j].step.name - 1] == names[j])
			++j;
		if (j == t->nsteps)
			return o;
	}
	fail(__LINE__, names);
	return NULL;
}

/* Independently compare replay with pairwise inclusive lifetime overlap. */
static bool disjoint(const RefOrder *o)
{
	RefLocation used[REF_VERSIONS * REF_CELLS];
	RefLifetime interval[REF_VERSIONS * REF_CELLS];
	int         n = 0;
	for (int v = 1; v <= REF_VERSIONS; ++v) {
		for (int c = 0; c < REF_CELLS; ++c) {
			RefLifetime l = o->life[v][c];
			if (!l.end)
				continue;
			CHECK(l.begin <= l.end);
			RefLocation loc = binding.cell[v][c];
			if (!loc.allocation)
				return false;
			for (int i = 0; i < n; ++i)
				if (loc.allocation == used[i].allocation && loc.offset == used[i].offset &&
				    l.begin <= interval[i].end && interval[i].begin <= l.end)
					return false;
			used[n]       = loc;
			interval[n++] = l;
		}
	}
	return true;
}

static void run(const char *name, RefVerdict verdict)
{
	variant = name;
	ref_enumerate(&program, &binding, &profile, &answers);
	CHECK(answers.verdict == verdict);
	CHECK((answers.minimum < 0) == (verdict != REF_OK));
	if (verdict == REF_INVALID || verdict == REF_LIMIT)
		CHECK(!answers.logical && answers.error);
	for (int i = 0; i < answers.logical; ++i) {
		const RefOrder *o = &answers.order[i];
		CHECK(o->safe == disjoint(o));
		CHECK((o->minimum < 0) == !o->partitions);
	}
}

static void counts(const char *name, int logical, int safe, int partitions, int minimum)
{
	run(name, REF_OK);
	printf("%-32s %3d logical %3d safe %5d partitions %2d minimum\n",
	name, answers.logical, answers.safe, answers.partitions, answers.minimum);
	if (answers.logical != logical || answers.safe != safe ||
	    answers.partitions != partitions || answers.minimum != minimum) {
		fprintf(stderr, "Expected logical=%d safe=%d partitions=%d minimum=%d\n",
		logical, safe, partitions, minimum);
		fail(__LINE__, "counts disagree");
	}
}

/* In the single-record examples all supersets of the unique best cuts
 * work. Check every mask, including cuts beyond the end of the sequence. */
static const RefOrder *plans(const char *names, unsigned best)
{
	const RefOrder *o = order(names);
	CHECK(o->safe);
	unsigned masks = 1u << (o->trace.nsteps - 1);
	for (unsigned mask = 0; mask < REF_MASKS; ++mask) {
		bool feasible = mask < masks && (best & mask) == best;
		if ((o->cuts[mask] == REF_OK) != feasible) {
			fprintf(stderr, "Order %s mask %u expected feasible=%d, verdict=%d\n",
			names, mask, feasible, o->cuts[mask]);
			fail(__LINE__, "partition set disagrees");
		}
	}
	CHECK(o->minimum == 1 + !!(best & 1) + !!(best & 2) + !!(best & 4));
	return o;
}

static void check_permutation(const RefProgram *p)
{
	ref_enumerate(p, &binding, &profile, &shuffled);
	CHECK(shuffled.verdict == answers.verdict && shuffled.logical == answers.logical);
	CHECK(shuffled.safe == answers.safe && shuffled.partitions == answers.partitions);
	CHECK(shuffled.minimum == answers.minimum);
	bool seen[REF_ORDERS] = {0};
	for (int i = 0; i < shuffled.logical; ++i) {
		const RefOrder *b                  = &shuffled.order[i];
		char            names[REF_OPS + 1] = {0};
		for (int j = 0; j < b->trace.nsteps; ++j)
			names[j] = alphabet[b->trace.run[j].step.name - 1];
		const RefOrder *a = order(names);
		CHECK(!seen[a - answers.order]);
		seen[a - answers.order] = true;
		CHECK(b->safe == a->safe && b->minimum == a->minimum && b->partitions == a->partitions);
		CHECK(ref_check(&answers, &b->trace, 0) != REF_WRONG_TRACE);
		for (int v = 1; v <= REF_VERSIONS; ++v)
			for (int c = 0; c < REF_CELLS; ++c)
				life(a, v, c, b->life[v][c].begin, b->life[v][c].end);
		for (unsigned mask = 0; mask < REF_MASKS; ++mask)
			CHECK(a->cuts[mask] == b->cuts[mask] && a->blocked[mask] == b->blocked[mask]);
	}
	++permutations;
}

/* Enumerate all declaration permutations, then gather records by worker.
 * Worker ownership is external to the invocation, never an ordering edge. */
static void permute_declarations(void)
{
	int n = program.nops, total = 1;
	for (int i = 2; i <= n; ++i)
		total *= i;
	for (permutation = 0; permutation < total; ++permutation) {
		int indices[REF_OPS], code = permutation;
		for (int i = 0; i < n; ++i)
			indices[i] = i;
		for (int i = n; i > 1; --i) {
			int j = code % i, saved = indices[i - 1];
			indices[i - 1] = indices[j];
			indices[j]     = saved;
			code /= i;
		}
		for (workers = 0; workers < 4; ++workers) {
			RefProgram p  = program;
			int        at = 0;
			for (int worker = 0; worker < 3; ++worker) {
				for (int i = 0; i < n; ++i) {
					int       index            = indices[i];
					const int scatter[REF_OPS] = {2, 0, 1, 1, 0};
					const int owner[]          = {0, 2 * index / n, index % 2, scatter[index]};
					if (owner[workers] == worker)
						p.op[at++] = program.op[index];
				}
			}
			CHECK(at == n);
			for (int j = 0; j < n; ++j) {
				RefStep *s = &p.op[j].step;
				for (int w = 0; w < s->nwrites / 2; ++w) {
					RefWrite saved               = s->write[w];
					s->write[w]                  = s->write[s->nwrites - 1 - w];
					s->write[s->nwrites - 1 - w] = saved;
				}
			}
			for (int v = 0; v < p.nversions; ++v)
				p.version[v] = program.version[(v + permutation + workers) % p.nversions];
			for (int j = 0; j < p.npairs; ++j)
				p.pair[j] = program.pair[p.npairs - 1 - j];
			for (int j = 0; j < p.noutputs; ++j)
				p.output[j] = program.output[p.noutputs - 1 - j];
			check_permutation(&p);
		}
	}
	permutation = workers = 0;
}

static void reject(const RefTrace *bad, unsigned mask, int line)
{
	RefVerdict verdict = ref_check(&answers, bad, mask);
	if (verdict != REF_WRONG_TRACE) {
		fprintf(stderr, "Corrupted trace mask=%u verdict=%d\n", mask, verdict);
		fail(line, "expected a trace mismatch");
	}
	++faults;
}

#define REJECT(trace, mask) reject(&(trace), mask, __LINE__)

static void replacement(void)
{
	start("1B2");
	program.version[0] = (RefVersion){.name = 1, .extent = 1, .imported = true, .entry = {7}};
	program.version[1] = (RefVersion){.name = 2, .extent = 1};
	program.nversions  = 2;
	RefOperation *a1   = operation('A');
	RefOperation *b    = operation('B');
	RefOperation *a2   = operation('A');
	read_one(a1, 1, 1);
	emit(a1, 's', true);
	write_cells(b, 2, 1);
	b->step.parameter[0] = 9;
	read_one(a2, 2, 1);
	emit(a2, 's', true);
	before(1, 3);
	output(1, 2, 1);

	binding.cell[2][0] = binding.cell[1][0];
	counts("replacement, shared", 2, 1, 1, 3);
	permute_declarations();
	const RefOrder *early = order("B12");
	CHECK(!early->safe && ref_check(&answers, &early->trace, 1) == REF_UNSAFE);
	plans("1B2", 3);
	life(early, 1, 0, 0, 3);
	life(early, 2, 0, 2, 7);

	binding.cell[2][0].allocation = 2;
	counts("replacement, separate", 2, 2, 3, 2);
	permute_declarations();
	const RefOrder *late = plans("1B2", 3);
	early                = plans("B12", 1);
	life(late, 1, 0, 0, 1);
	life(late, 2, 0, 4, 7);
	for (int i = 0; i < 2; ++i) {
		const RefOrder *o = &answers.order[i];
		CHECK(o->trace.nevents == 2 && o->trace.noutputs == 1);
		event(o, 0, 1, 's', 7);
		event(o, 1, 3, 's', 9);
		check_cell(o->trace.output[0].cell[0], 2, 0, 2, 9);
		check_cell(o->trace.run[o == late ? 0 : 1].read[0][0][0], 1, 0, 0, 7);
		check_cell(o->trace.run[2].read[0][0][0], 2, 0, 2, 9);
	}
	CHECK(ref_check(&answers, &late->trace, 3) == REF_NONMINIMAL);
	CHECK(ref_check(&answers, &early->trace, 1) == REF_OK);
	CHECK(ref_check(&answers, &early->trace, 3) == REF_NONMINIMAL);
	CHECK(ref_check(&answers, &early->trace, 2) == REF_UNSUPPORTED);
	CHECK(early->blocked[2] == REF_MIXED_CLASSES);
	CHECK(early->blocked[0] == (REF_MIXED_CLASSES | REF_OVER_CAPACITY));
	CHECK(ref_check(&answers, &early->trace, 5) == REF_BAD_CUT);

	/* Hand expansion of [B] [A1 A2], independent of the interpreter. */
	RefTrace candidate              = {.nsteps = 3, .nevents = 2, .noutputs = 1};
	candidate.run[0].step           = (RefStep){.name = 2, .function = REF_LITERAL, .parameter = {9}, .nrecords = 1};
	candidate.run[0].step.nwrites   = 1;
	candidate.run[0].step.write[0]  = (RefWrite){2, 1, 1};
	candidate.run[0].result[0][0]   = 9;
	candidate.run[1].step           = (RefStep){.name = 1, .function = REF_ADD, .nrecords = 1};
	candidate.run[2].step           = (RefStep){.name = 3, .function = REF_ADD, .nrecords = 1};
	candidate.run[1].step.record[0] = (RefRecord){.nreads = 1, .read = {{1, 1}}};
	candidate.run[2].step.record[0] = (RefRecord){.nreads = 1, .read = {{2, 1}}};
	candidate.run[1].read[0][0][0]  = (RefCell){1, 0, 0, 7};
	candidate.run[2].read[0][0][0]  = (RefCell){2, 0, 2, 9};
	candidate.event[0]              = (RefEvent){1, 0, {'s', true}, 7};
	candidate.event[1]              = (RefEvent){3, 0, {'s', true}, 9};
	candidate.output[0]             = (RefExit){.request = {1, {2, 1}}, .cell = {{2, 0, 2, 9}}};
	CHECK(ref_check(&answers, &candidate, 1) == REF_OK);
	candidate.run[2].step.record[0] = candidate.run[1].step.record[0];
	candidate.run[2].read[0][0][0]  = candidate.run[1].read[0][0][0];
	REJECT(candidate, 1);
	candidate          = early->trace;
	candidate.event[0] = early->trace.event[1];
	candidate.event[1] = early->trace.event[0];
	REJECT(candidate, 1);
	candidate.run[1] = early->trace.run[2];
	candidate.run[2] = early->trace.run[1];
	REJECT(candidate, 1); /* B A2 A1 has correct reads and exit. */
	program.npairs = 0;
	run("unordered effects", REF_OK);
	CHECK(answers.logical == 3 && ref_check(&answers, &candidate, 1) == REF_OK);
	program.npairs = 1;

	profile.capacity = 1;
	run("capacity one", REF_OK);
	CHECK(answers.minimum == 3 && answers.partitions == 2);
	profile.capacity = 2;
	a2->before       = true;
	run("break before A2", REF_OK);
	CHECK(answers.minimum == 3 && answers.partitions == 2);
	CHECK(ref_check(&answers, &order("B12")->trace, 1) == REF_BAD_CUT);
	a2->before = false;

	program.version[0].entry[0] = 9;
	run("equal input values", REF_OK);
	candidate                      = order("B12")->trace;
	candidate.run[1].read[0][0][0] = candidate.run[2].read[0][0][0];
	REJECT(candidate, 1); /* Only the actual source changed. */
	candidate                                       = order("B12")->trace;
	candidate.run[1].step.record[0].read[0].version = 2;
	REJECT(candidate, 1);
	binding.cell[2][0] = binding.cell[1][0];
	run("equal values, shared", REF_OK);
	CHECK(!order("B12")->safe);
	before(2, 1);
	run("forced overwrite", REF_UNSAFE);
	CHECK(answers.logical == 1 && answers.safe == 0 && answers.partitions == 0);

	program.noutputs = a1->nevents = a2->nevents = 0;
	run("no roots", REF_OK);
	const RefOrder *empty = order("");
	CHECK(answers.logical == 1 && answers.safe == 1 && answers.partitions == 1 && answers.minimum == 0);
	CHECK(!empty->trace.nevents && !empty->trace.noutputs && !empty->trace.nsteps);
	CHECK(ref_check(&answers, &empty->trace, 0) == REF_OK);
	for (int v = 1; v <= REF_VERSIONS; ++v)
		for (int c = 0; c < REF_CELLS; ++c)
			life(empty, v, c, 0, 0);
}

static void effects(void)
{
	start("FDL");
	program.version[0] = (RefVersion){.name = 1, .extent = 1};
	program.version[1] = (RefVersion){.name = 2, .extent = 1};
	program.nversions  = 2;
	RefOperation *f    = operation('E');
	RefOperation *d    = operation('U');
	RefOperation *l    = operation('E');
	write_cells(f, 1, 1);
	f->step.parameter[0] = 4;
	emit(f, 'o', false);
	read_one(d, 1, 1);
	write_cells(d, 2, 1);
	d->step.parameter[0] = 1;
	emit(l, 'c', false);
	before(2, 3);
	before(1, 2); /* Both data and explicit order. */
	counts("ordered effects, D omitted", 1, 1, 2, 1);
	permute_declarations();
	const RefOrder *o = plans("FL", 0);
	event(o, 0, 1, 'o', -1);
	event(o, 1, 3, 'c', -1);
	CHECK(o->trace.nevents == 2 && o->trace.noutputs == 0);
	life(o, 1, 0, 2, 2);
	life(o, 2, 0, 0, 0);
	d->before = d->after   = true;
	profile.unsupported[2] = true;
	run("omitted breaks", REF_OK);
	plans("FL", 0);
	f->after = true;
	run("break after F", REF_OK);
	plans("FL", 1);
	f->after = d->before = d->after = profile.unsupported[2] = false;
	program.npairs                                           = 1;
	run("data alone through dead D", REF_OK);
	CHECK(answers.logical == 2 && answers.partitions == 4);
	o = plans("LF", 0);
	life(o, 1, 0, 4, 4);
	event(o, 0, 3, 'c', -1);
	event(o, 1, 1, 'o', -1);
	RefTrace reversed = o->trace;
	program.npairs    = 2;
	run("restore explicit chain", REF_OK);
	REJECT(reversed, 0);

	output(10, 2, 1);
	counts("ordered effects, u required", 1, 1, 1, 3);
	permute_declarations();
	o = plans("FDL", 3);
	life(o, 1, 0, 2, 3);
	life(o, 2, 0, 4, 7);
	check_cell(o->trace.run[1].read[0][0][0], 1, 0, 1, 4);
	check_cell(o->trace.output[0].cell[0], 2, 0, 2, 5);
	event(o, 0, 1, 'o', -1);
	event(o, 1, 3, 'c', -1);
	program.npairs     = 1;
	binding.cell[2][0] = binding.cell[1][0];
	run("read then replace in D", REF_OK);
	CHECK(answers.logical == 1);
	plans("FDL", 3);
	output(11, 1, 1);
	run("both outputs share", REF_UNSAFE);
	life(order("FDL"), 1, 0, 2, 7);
}

static void partial_order(const char *names, unsigned best, int last_x1, int write_y)
{
	const RefOrder *o = plans(names, best);
	const RefTrace *t = &o->trace;
	CHECK(t->nevents == 2 && t->noutputs == 1);
	life(o, 1, 0, 2, 9);
	life(o, 1, 1, 2, last_x1);
	life(o, 1, 2, 0, 0);
	life(o, 2, 0, 0, 0);
	life(o, 2, 1, write_y, 9);
	life(o, 2, 2, write_y, 9);
	check_cell(t->output[0].cell[0], 1, 0, 1, 4);
	check_cell(t->output[0].cell[1], 2, 1, 3, 8);
	check_cell(t->output[0].cell[2], 2, 2, 3, 9);
	int r = (int)(strchr(names, 'R') - names);
	int l = (int)(strchr(names, 'L') - names);
	check_cell(t->run[r].read[0][0][1], 1, 1, 1, 5);
	CHECK(t->run[l].step.record[0].read[0].version == 2);
	check_cell(t->run[l].read[0][0][0], 1, 0, 1, 4);
	event(o, r < l ? 0 : 1, 4, 'o', 5);
	event(o, l < r ? 0 : 1, 5, 'l', 4);
}

static void partial(void)
{
	start("PQURL");
	program.version[0] = (RefVersion){.name = 1, .extent = 3};
	program.version[1] = (RefVersion){.name = 2, .extent = 3, .parent = 1};
	program.nversions  = 2;
	RefOperation *p    = operation('W');
	RefOperation *q    = operation('W');
	RefOperation *u    = operation('W');
	RefOperation *r    = operation('A');
	RefOperation *l    = operation('A');
	write_cells(p, 1, 3);
	p->step.parameter[0] = 4;
	p->step.parameter[1] = 5;
	write_cells(q, 1, 4);
	q->step.parameter[2] = 6;
	write_cells(u, 2, 6);
	u->step.parameter[1] = 8;
	u->step.parameter[2] = 9;
	read_one(r, 1, 2);
	emit(r, 'o', true);
	read_one(l, 2, 1);
	emit(l, 'l', true);
	output(1, 2, 7);

	RefBinding separate = binding;
	for (int c = 0; c < 3; ++c)
		binding.cell[2][c] = binding.cell[1][c];
	counts("partial replacement, shared", 8, 3, 5, 3);
	permute_declarations();
	partial_order("PRUL", 7, 3, 6);
	partial_order("PRLU", 5, 3, 8);
	partial_order("PLRU", 5, 5, 8);
	CHECK(!order("PURL")->safe && !order("UPRL")->safe);
	RefTrace candidate = order("PURL")->trace;
	CHECK(ref_check(&answers, &candidate, 2) == REF_UNSAFE);

	binding = separate;
	counts("partial replacement, separate", 8, 8, 22, 2);
	permute_declarations();
	CHECK(ref_check(&answers, &candidate, 2) == REF_OK);
	partial_order("PURL", 2, 5, 4);
	plans("UPRL", 2);
	plans("PRUL", 7);
	plans("PRLU", 5);
	plans("UPLR", 2);
	plans("PULR", 2);
	plans("PLUR", 7);
	plans("PLRU", 5);

	candidate.run[3].step.record[0].read[0].version = 1;
	REJECT(candidate, 2); /* Same resolved cell, wrong request. */
	candidate                           = order("PURL")->trace;
	candidate.output[0].cell[0].version = 2;
	REJECT(candidate, 2);
}

static void possible(void)
{
	start("TR");
	program.version[0] = (RefVersion){.name = 1, .extent = 1, .imported = true, .entry = {3}};
	program.version[1] = (RefVersion){.name = 2, .extent = 1, .parent = 1};
	program.version[2] = (RefVersion){.name = 3, .extent = 1};
	program.nversions  = 3;
	RefOperation *t    = operation('T');
	RefOperation *r    = operation('R');
	write_cells(t, 2, 1);
	t->step.write[0].guaranteed = 0;
	emit(t, 't', false);
	read_one(r, 1, 1);
	write_cells(r, 3, 1);
	output(1, 3, 1);
	binding.cell[2][0] = binding.cell[1][0];
	counts("possible write, shared", 2, 1, 1, 2);
	permute_declarations();
	const RefOrder *o = plans("RT", 1);
	CHECK(!order("TR")->safe);
	life(o, 1, 0, 0, 1);
	life(o, 3, 0, 2, 5);
	life(o, 2, 0, 4, 4);
	event(o, 0, 1, 't', -1);
	check_cell(o->trace.run[0].read[0][0][0], 1, 0, 0, 3);
	check_cell(o->trace.output[0].cell[0], 3, 0, 2, 3);
	binding.cell[2][0].allocation = 2;
	counts("possible write, separate", 2, 2, 2, 2);
	permute_declarations();
	plans("RT", 1);
	o = plans("TR", 1);
	life(o, 1, 0, 0, 3);
	life(o, 3, 0, 4, 5);
	life(o, 2, 0, 2, 2);
	event(o, 0, 1, 't', -1);
	check_cell(o->trace.run[1].read[0][0][0], 1, 0, 0, 3);
	check_cell(o->trace.output[0].cell[0], 3, 0, 2, 3);
	read_one(r, 2, 1);
	run("possible is undefined, separate", REF_INVALID);
	binding.cell[2][0] = binding.cell[1][0];
	run("possible is undefined, shared", REF_INVALID);
	program.noutputs = 0;
	run("undefined dead read", REF_INVALID);
}

static void writers(void)
{
	start("PQAB");
	program.version[0] = (RefVersion){.name = 1, .extent = 1};
	program.version[1] = (RefVersion){.name = 2, .extent = 1};
	program.nversions  = 2;
	RefOperation *p    = operation('W');
	RefOperation *q    = operation('W');
	RefOperation *a    = operation('E');
	RefOperation *b    = operation('E');
	write_cells(p, 1, 1);
	write_cells(q, 2, 1);
	p->step.parameter[0] = 1;
	q->step.parameter[0] = 2;
	read_one(a, 1, 1);
	read_one(b, 2, 1);
	emit(a, 'e', true);
	emit(b, 'e', true);
	binding.cell[2][0] = binding.cell[1][0];
	counts("two writers, shared", 6, 2, 2, 4);
	permute_declarations();
	const RefOrder *o = plans("PAQB", 7);
	event(o, 0, 3, 'e', 1);
	event(o, 1, 4, 'e', 2);
	life(o, 1, 0, 2, 3);
	life(o, 2, 0, 6, 7);
	o = plans("QBPA", 7);
	event(o, 0, 4, 'e', 2);
	event(o, 1, 3, 'e', 1);
	life(o, 1, 0, 6, 7);
	life(o, 2, 0, 2, 3);
	CHECK(!order("PQAB")->safe && !order("QPBA")->safe);
	binding.cell[2][0].allocation = 2;
	counts("two writers, separate", 6, 6, 18, 2);
	permute_declarations();
	plans("PAQB", 7);
	plans("QBPA", 7);
	plans("PQBA", 2);
	plans("QPAB", 2);
	plans("QPBA", 2);
	o = plans("PQAB", 2);
	event(o, 0, 3, 'e', 1);
	event(o, 1, 4, 'e', 2);
	life(o, 1, 0, 2, 5);
	life(o, 2, 0, 4, 7);
}

static void repeated(void)
{
	start("S");
	program.version[0] = (RefVersion){.name = 1, .extent = 2, .imported = true, .entry = {4, 8}};
	program.version[1] = (RefVersion){.name = 2, .extent = 1};
	program.nversions  = 2;
	RefOperation *s    = operation('S');
	s->step.nrecords   = 3;
	s->step.function   = REF_MAXIMUM;
	for (int i = 0; i < 3; ++i)
		s->step.record[i] = (RefRecord){.ordinal = i, .label = 41, .local = i, .nreads = 1, .read = {{1, i == 2 ? 2u : 1u}}};
	s->splits = 3;
	write_cells(s, 2, 1);
	emit(s, 'm', true);
	output(1, 2, 1);
	counts("repeated input", 1, 1, 3, 2);
	permute_declarations();
	const RefOrder *o = order("S");
	life(o, 1, 0, 0, 1);
	life(o, 1, 1, 0, 1);
	life(o, 2, 0, 2, 3);
	CHECK(o->trace.nevents == 1);
	event(o, 0, 1, 'm', 8);
	const RefTrace good = o->trace;
	check_cell(good.output[0].cell[0], 2, 0, 1, 8);
	for (int i = 0; i < 3; ++i) {
		RefRecord rec = good.run[0].step.record[i];
		CHECK(rec.ordinal == i && rec.local == i && rec.label == 41);
		int index = i == 2;
		check_cell(good.run[0].read[i][0][index], 1, index, 0, index ? 8 : 4);
	}
	CHECK(ref_check(&answers, &good, 0) == REF_UNSUPPORTED);
	CHECK(ref_check(&answers, &good, 1) == REF_OK);
	CHECK(ref_check(&answers, &good, 2) == REF_OK);
	CHECK(ref_check(&answers, &good, 3) == REF_NONMINIMAL);
	CHECK(ref_check(&answers, &good, REF_MASKS) == REF_BAD_CUT);

	/* Drop the duplicate, keeping the maximum and exit exactly intact. */
	RefTrace bad = good;
	--bad.run[0].step.nrecords;
	bad.run[0].step.record[1] = good.run[0].step.record[2];
	bad.run[0].read[1][0][1]  = good.run[0].read[2][0][1];
	REJECT(bad, 1);
	bad                       = good;
	bad.run[0].step.record[1] = good.run[0].step.record[0];
	REJECT(bad, 1);
	bad                             = good;
	bad.run[0].step.record[2].local = 0;
	REJECT(bad, 2);
	bad                      = good;
	bad.event[bad.nevents++] = good.event[0];
	REJECT(bad, 1);
	bad                               = good;
	bad.run[0].step.record[1].ordinal = 0;
	REJECT(bad, 1);
	bad = good;
	bad.run[0].step.record[0].label++;
	REJECT(bad, 1);
	bad = good;
	bad.run[0].step.record[0].constant++;
	REJECT(bad, 1);
	bad = good;
	bad.run[0].read[0][0][0].value++;
	REJECT(bad, 1);
	bad = good;
	bad.run[0].result[0][0]++;
	REJECT(bad, 1);
	bad                                 = good;
	bad.run[0].step.write[0].guaranteed = 0;
	REJECT(bad, 1);
	bad = good;
	bad.event[0].value++;
	REJECT(bad, 1);

	s->splits = 0;
	run("splitting forbidden", REF_UNSUPPORTED);
	CHECK(answers.safe == 1 && answers.partitions == 0);
	CHECK(ref_check(&answers, &good, 1) == REF_BAD_CUT);
	CHECK(ref_check(&answers, &good, 0) == REF_UNSUPPORTED);
	s->splits = 1;
	run("only gap after zero", REF_OK);
	CHECK(answers.partitions == 1 && ref_check(&answers, &good, 2) == REF_BAD_CUT);
	s->splits     = 3;
	profile.carry = false;
	run("no snapshot across batches", REF_UNSUPPORTED);
	CHECK(ref_check(&answers, &good, 1) == REF_UNSUPPORTED);
	CHECK(order("S")->blocked[1] == REF_NO_SNAPSHOT);
	CHECK(order("S")->blocked[0] == REF_OVER_CAPACITY);
	profile.capacity = 3;
	run("fits without carrying", REF_OK);
	CHECK(answers.minimum == 1 && answers.partitions == 1);
	profile.carry = true;
	run("capacity three", REF_OK);
	CHECK(answers.minimum == 1 && answers.partitions == 4);
	profile.unsupported[1] = true;
	run("unsupported operation", REF_UNSUPPORTED);
	CHECK(order("S")->blocked[0] == REF_NO_OPERATION);
	profile.unsupported[1]    = false;
	profile.binding_supported = false;
	run("unsupported placement", REF_UNSUPPORTED);
	CHECK(order("S")->blocked[0] == REF_NO_BINDING);
	CHECK(answers.safe == 1);
}

static void regions(void)
{
	start("PQTR");
	program.version[0] = (RefVersion){.name = 1, .extent = 4};
	program.version[1] = (RefVersion){.name = 2, .extent = 4, .parent = 1};
	program.version[2] = (RefVersion){.name = 3, .extent = 4, .parent = 2};
	program.version[3] = (RefVersion){.name = 6, .extent = 1};
	program.nversions  = 4;
	RefOperation *p    = operation('A');
	RefOperation *q    = operation('A');
	RefOperation *t    = operation('A');
	RefOperation *r    = operation('A');
	write_cells(p, 1, 1);
	write_cells(p, 1, 4);
	p->step.parameter[0] = 2;
	p->step.parameter[2] = 7;
	write_cells(q, 1, 2);
	q->step.parameter[1] = 5;
	write_cells(t, 2, 8);
	write_cells(t, 3, 8);
	t->step.write[1].guaranteed = 0;
	r->step.function            = REF_MAXIMUM;
	r->step.record[0]           = (RefRecord){.nreads = 3, .read = {{3, 7}, {3, 5}, {3, 5}}};
	write_cells(r, 6, 1);
	emit(r, 'a', false);
	emit(r, 'b', true);
	output(19, 6, 1);
	output(15, 6, 1);
	/* Both ancestors' writes at index 3 are dead. All three live
	 * input cells come from version 1, through two layers of gaps. */
	binding.cell[2][3].allocation = binding.cell[3][3].allocation = 0;
	run("multiple writers, slots, outputs and events", REF_OK);
	CHECK(answers.logical == 2 && answers.minimum == 2 && answers.partitions == 6);
	permute_declarations();
	const RefTrace good = order("PQR")->trace;
	CHECK(order("QPR")->safe && good.nevents == 2 && good.noutputs == 2);
	CHECK(good.event[0].effect.kind == 'a' && good.event[1].effect.kind == 'b');
	CHECK(good.event[1].ordinal == 1 && good.event[1].value == 7);
	check_cell(good.run[2].read[0][0][1], 1, 1, 2, 5);
	for (int k = 0; k < 3; ++k) {
		check_cell(good.run[2].read[0][k][0], 1, 0, 1, 2);
		check_cell(good.run[2].read[0][k][2], 1, 2, 1, 7);
	}
	for (int i = 0; i < 2; ++i)
		check_cell(good.output[i].cell[0], 6, 0, 4, 7);
	RefTrace bad = good;
	--bad.run[2].step.record[0].nreads;
	REJECT(bad, 1);
	bad                            = good;
	bad.run[2].read[0][2][2].index = 0;
	REJECT(bad, 1);
	bad = good;
	bad.run[0].step.parameter[0]++;
	REJECT(bad, 1);
	bad                  = good;
	bad.event[1].ordinal = 0;
	REJECT(bad, 1);
	bad           = good;
	bad.output[1] = good.output[0];
	REJECT(bad, 1);
	bad                      = good;
	bad.run[0].step.write[1] = good.run[0].step.write[0];
	REJECT(bad, 1);
}

static void invalid(void)
{
	start("PQ");
	program.version[0] = (RefVersion){.name = 1, .extent = 2};
	program.version[1] = (RefVersion){.name = 2, .extent = 2};
	program.nversions  = 2;
	RefOperation *p    = operation('P');
	RefOperation *q    = operation('Q');
	write_cells(p, 1, 1);
	write_cells(q, 2, 1);
	run("unrequested gaps, no roots", REF_OK);
	const RefProgram base = program;

	before(1, 2);
	before(2, 1);
	run("dead explicit cycle", REF_INVALID);
	program = base;
	before(2, 2);
	run("explicit self edge", REF_INVALID);
	program = base;
	read_one(p, 2, 1);
	read_one(q, 1, 1);
	run("dead data cycle", REF_INVALID);
	program = base;
	read_one(p, 2, 1);
	before(1, 2);
	run("mixed cycle", REF_INVALID);
	program = base;
	read_one(p, 1, 1);
	run("self read", REF_INVALID);
	program                   = base;
	program.version[0].parent = 2;
	program.version[1].parent = 1;
	run("dead parent cycle", REF_INVALID);
	program                   = base;
	program.version[0].parent = 2;
	program.version[1].extent = 1;
	run("different parent extent", REF_INVALID);
	program                   = base;
	program.version[0].parent = 3;
	run("missing parent", REF_INVALID);
	program = base;
	read_one(q, 1, 2);
	run("dead read in a gap", REF_INVALID);
	program = base;
	output(1, 2, 3);
	run("missing exit cell", REF_INVALID);
	program = base;
	read_one(q, 1, 4);
	run("read outside extent", REF_INVALID);
	program = base;
	read_one(q, 3, 1);
	run("missing read version", REF_INVALID);
	program = base;
	before(1, 2);
	p->step.write[0].guaranteed      = 0;
	q->step.write[q->step.nwrites++] = (RefWrite){1, 1, 0};
	run("ordered overlapping possible writes", REF_INVALID);
	program                     = base;
	p->step.write[0].guaranteed = 3;
	run("guarantee beyond possible", REF_INVALID);
	program                   = base;
	q->step.write[0].possible = 5;
	run("possible outside extent", REF_INVALID);
	program                     = base;
	program.version[0].imported = true;
	run("write into import", REF_INVALID);
	program         = base;
	q->step.nwrites = 0;
	run("produced version without writes", REF_INVALID);
	program      = base;
	p->step.name = 2;
	run("duplicate operation", REF_INVALID);
	program                 = base;
	program.version[0].name = 2;
	run("duplicate version", REF_INVALID);
	program = base;
	output(4, 1, 1);
	output(4, 2, 1);
	run("duplicate output", REF_INVALID);
	program = base;
	before(1, 0);
	run("missing order endpoint", REF_INVALID);
	program                   = base;
	p->step.record[0].ordinal = 1;
	run("record ordinal", REF_INVALID);
	program          = base;
	p->step.nrecords = 0;
	run("missing empty record", REF_INVALID);
	program   = base;
	p->splits = 1;
	run("split at end", REF_INVALID);
	program          = base;
	p->step.function = REF_MAXIMUM;
	run("maximum of nothing", REF_INVALID);
	program          = base;
	p->step.function = (RefFunction)42;
	run("unknown function", REF_INVALID);
	program = base;
	read_one(q, 1, 1);
	q->step.record[0].read[1] = (RefSelection){1, 1};
	q->step.record[0].nreads  = 2;
	run("scalar add with repeated input", REF_INVALID);
}

static void storage(void)
{
	start("");
	program.nversions  = 1;
	program.version[0] = (RefVersion){.name = 1, .extent = 2, .imported = true, .entry = {7, 7}};
	output(1, 1, 1);
	output(2, 1, 1);
	binding.cell[1][1].allocation = 0;
	run("import only, unused cell unbound", REF_OK);
	CHECK(answers.logical == 1 && answers.partitions == 1 && answers.minimum == 0);
	const RefOrder *o = order("");
	life(o, 1, 0, 0, 1);
	life(o, 1, 1, 0, 0);
	check_cell(o->trace.output[1].cell[0], 1, 0, 0, 7);
	program.output[1].select.region = 2;
	run("used import unbound", REF_UNSAFE);
	binding.cell[1][1] = binding.cell[1][0];
	run("colliding imports with equal values", REF_UNSAFE);

	start("W");
	program.nversions  = 1;
	program.version[0] = (RefVersion){.name = 1, .extent = 2};
	RefOperation *w    = operation('W');
	emit(w, 'e', false);
	write_cells(w, 1, 3);
	binding.cell[1][1] = binding.cell[1][0];
	run("equal unread definitions at one instant", REF_UNSAFE);
	life(order("W"), 1, 0, 2, 2);
	life(order("W"), 1, 1, 2, 2);
	w->step.write[0].guaranteed = 1;
	run("simultaneous definition and clobber", REF_UNSAFE);
	binding.cell[1][1].offset = 1;
	output(1, 1, 1);
	run("partial guarantee on separate offsets", REF_OK);
	life(order("W"), 1, 0, 2, 3);
	life(order("W"), 1, 1, 2, 2);
	binding.cell[1][1].allocation = 0;
	run("possible write unbound", REF_UNSAFE);
	program.output[0].select.region = 3;
	profile.binding_supported       = false;
	run("undefined output before binding or profile", REF_INVALID);
}

static void bounds(void)
{
	start("ABCDE");
	program.nversions  = 1;
	program.version[0] = (RefVersion){.name = 1, .extent = 1, .imported = true, .entry = {6}};
	RefOperation *a    = operation('X');
	a->step.function   = REF_MAXIMUM;
	a->step.nrecords   = 4;
	for (int i = 0; i < 4; ++i)
		a->step.record[i] = (RefRecord){.ordinal = i, .nreads = 1, .read = {{1, 1}}};
	a->splits = 7;
	emit(a, 'a', true);
	for (int i = 1; i < 5; ++i)
		emit(operation('X'), 'a' + i, false);
	profile.capacity = 8;
	counts("all masks, five live steps", 120, 120, 120 * 128, 1);
	for (int i = 0; i < answers.logical; ++i) {
		const RefOrder *o = &answers.order[i];
		CHECK(o->partitions == 128 && o->minimum == 1);
		CHECK(ref_check(&answers, &o->trace, 127) == REF_NONMINIMAL);
	}
	/* Eight records have 34 tilings of lengths one and two. The unique
	 * four-batch tiling cuts after records 1, 3 and 5, even inside A. */
	profile.capacity = 2;
	counts("capacity two, eight records", 120, 120, 120 * 34, 4);
	for (int i = 0; i < answers.logical; ++i) {
		const RefOrder *o = &answers.order[i];
		CHECK(o->partitions == 34 && o->minimum == 4);
		CHECK(ref_check(&answers, &o->trace, 42) == REF_OK);
	}
	profile.carry = false;
	run("four-record step without carry", REF_UNSUPPORTED);
	CHECK(answers.safe == 120);
	profile.carry = true;
	a->before = a->after = true;
	run("both ends of a split step", REF_OK);
	const RefOrder *o = order("BACDE");
	CHECK(o->minimum == 5 && ref_check(&answers, &o->trace, 42) == REF_BAD_CUT);
	CHECK(ref_check(&answers, &o->trace, 85) == REF_NONMINIMAL);
	RefOperation *b  = &program.op[1];
	b->step          = a->step;
	b->step.name     = 2;
	b->step.nrecords = 2;
	run("nine records", REF_LIMIT);
	program.nops = REF_OPS + 1;
	run("operation count exceeds array", REF_LIMIT);
}

int main(int argc, char **argv)
{
	executable = argv[0];
	const struct {
		const char *name;
		void (*test)(void);
	} groups[] = {
	{"replacement", replacement},
	{"effects", effects},
	{"partial", partial},
	{"possible", possible},
	{"writers", writers},
	{"repeated", repeated},
	{"regions", regions},
	{"invalid", invalid},
	{"storage", storage},
	{"bounds", bounds},
	};
	int ran = 0;
	for (size_t i = 0; i < sizeof groups / sizeof groups[0]; ++i) {
		group = groups[i].name;
		if (argc > 2 || (argc == 2 && strcmp(group, argv[1])))
			continue;
		groups[i].test();
		++ran;
	}
	if (!ran) {
		fprintf(stderr, "Usage: %s [group]\n", argv[0]);
		return EXIT_FAILURE;
	}
	printf("Passed %d groups, %u declaration and worker layouts, %u rejected trace faults\n",
	ran, permutations, faults);
	return EXIT_SUCCESS;
}
