#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Each group is deterministic and can be replayed by name. Letters in
 * expected orders denote stable names 1, 2, ... in the fixture's alphabet. */
typedef struct {
	unsigned permutations, faults;
} Totals;

typedef struct {
	const char *executable, *group, *alphabet, *variant;
	int         permutation, workers;
	Case        test;
	RefAnswers  answers, shuffled;
	Totals     *totals;
} Reference;

_Noreturn static void fail(const Reference *r, int line, const char *condition)
{
	const RefAnswers *a = &r->answers;
	fprintf(stderr, "%s:%d: %s\nReplay: %s %s\n", __FILE__, line, condition, r->executable, r->group);
	fprintf(stderr, "%s, names=%s, permutation=%d worker layout=%d\n", r->variant, r->alphabet, r->permutation, r->workers);
	fprintf(stderr, "verdict=%d logical=%d safe=%d partitions=%d minimum=%d %s\n",
	a->verdict, a->logical, a->safe, a->partitions, a->minimum, a->error ? a->error : "");
	exit(EXIT_FAILURE);
}

#define CHECK(test) ((test) ? (void)0 : fail(r, __LINE__, #test))

static void check_cell(Reference *r, RefCell cell, int version, int index, int writer, unsigned value)
{
	CHECK(cell.version == version && cell.index == index && cell.writer == writer && cell.value == value);
}

static void life(Reference *r, const RefOrder *o, int version, int c, int begin, int end)
{
	RefLifetime l = o->life[version][c];
	CHECK(l.begin == begin && l.end == end);
}

static void check_event(Reference *r, const RefOrder *o, int i, int id, int kind, int payload)
{
	CHECK(i < o->trace.nevents);
	RefEvent e = o->trace.event[i];
	CHECK(e.op == id && e.ordinal == 0 && e.effect.kind == kind);
	CHECK(e.effect.payload == (payload >= 0));
	if (payload >= 0)
		CHECK(e.value == (unsigned)payload);
}

static const RefOrder *order(Reference *r, const char *names)
{
	const RefOrder *o = find_order(&r->answers, r->alphabet, names);
	if (o)
		return o;
	fail(r, __LINE__, names);
}

/* Independently compare replay with pairwise inclusive lifetime overlap. */
static bool disjoint(Reference *r, const RefOrder *o)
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
			RefLocation loc = r->test.binding.cell[v][c];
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

static void run(Reference *r, const char *name, RefVerdict verdict)
{
	RefAnswers *a = &r->answers;
	r->variant    = name;
	ref_enumerate(&r->test.program, &r->test.binding, &r->test.profile, a);
	CHECK(a->verdict == verdict);
	CHECK((a->minimum < 0) == (verdict != REF_OK));
	if (verdict == REF_INVALID || verdict == REF_LIMIT)
		CHECK(!a->logical && a->error);
	for (int i = 0; i < a->logical; ++i) {
		const RefOrder *o = &a->order[i];
		CHECK(o->safe == disjoint(r, o));
		CHECK((o->minimum < 0) == !o->partitions);
	}
}

/* In the single-record examples all supersets of the unique best cuts
 * work. Check every mask, including cuts beyond the end of the sequence. */
static const RefOrder *plans(Reference *r, const char *names, unsigned best)
{
	const RefOrder *o = order(r, names);
	CHECK(o->safe);
	unsigned masks = 1u << (o->trace.nsteps - 1);
	for (unsigned mask = 0; mask < REF_MASKS; ++mask) {
		bool feasible = mask < masks && (best & mask) == best;
		if ((o->cuts[mask] == REF_OK) != feasible) {
			fprintf(stderr, "Order %s mask %u expected feasible=%d, verdict=%d\n",
			names, mask, feasible, o->cuts[mask]);
			fail(r, __LINE__, "partition set disagrees");
		}
	}
	CHECK(o->minimum == 1 + !!(best & 1) + !!(best & 2) + !!(best & 4));
	return o;
}

static void check_permutation(Reference *r, const RefProgram *p)
{
	const RefAnswers *original = &r->answers;
	RefAnswers       *shuffled = &r->shuffled;
	ref_enumerate(p, &r->test.binding, &r->test.profile, shuffled);
	CHECK(shuffled->verdict == original->verdict && shuffled->logical == original->logical);
	CHECK(shuffled->safe == original->safe && shuffled->partitions == original->partitions);
	CHECK(shuffled->minimum == original->minimum);
	bool seen[REF_ORDERS] = {0};
	for (int i = 0; i < shuffled->logical; ++i) {
		const RefOrder *b                  = &shuffled->order[i];
		char            names[REF_OPS + 1] = {0};
		for (int j = 0; j < b->trace.nsteps; ++j)
			names[j] = r->alphabet[b->trace.run[j].step.name - 1];

		const RefOrder *match = order(r, names);
		CHECK(!seen[match - original->order]);
		seen[match - original->order] = true;
		CHECK(b->safe == match->safe && b->minimum == match->minimum && b->partitions == match->partitions);
		CHECK(ref_check(original, &b->trace, 0) != REF_WRONG_TRACE);
		for (int v = 1; v <= REF_VERSIONS; ++v)
			for (int c = 0; c < REF_CELLS; ++c)
				life(r, match, v, c, b->life[v][c].begin, b->life[v][c].end);
		for (unsigned mask = 0; mask < REF_MASKS; ++mask)
			CHECK(match->cuts[mask] == b->cuts[mask] && match->blocked[mask] == b->blocked[mask]);
	}
	++r->totals->permutations;
}

/* Enumerate all declaration permutations, then gather records by worker.
 * Worker ownership is external to the invocation, never an ordering edge. */
static void permute_declarations(Reference *r)
{
	const RefProgram *program = &r->test.program;
	int               n = program->nops, total = permutations(n);
	for (r->permutation = 0; r->permutation < total; ++r->permutation) {
		int indices[REF_OPS];
		permutation(n, r->permutation, indices, true);
		for (r->workers = 0; r->workers < 4; ++r->workers) {
			RefProgram p  = *program;
			int        at = 0;
			for (int worker = 0; worker < 3; ++worker) {
				for (int i = 0; i < n; ++i) {
					int       index            = indices[i];
					const int scatter[REF_OPS] = {2, 0, 1, 1, 0};
					const int owner[]          = {0, 2 * index / n, index % 2, scatter[index]};
					if (owner[r->workers] == worker)
						p.op[at++] = program->op[index];
				}
			}
			CHECK(at == n);
			reverse_lists(&p, program);
			for (int v = 0; v < p.nversions; ++v)
				p.version[v] = program->version[(v + r->permutation + r->workers) % p.nversions];
			check_permutation(r, &p);
		}
	}
	r->permutation = r->workers = 0;
}

static void counts(Reference *r, const char *name, int logical, int safe, int partitions, int minimum, bool shuffle)
{
	RefAnswers *a = &r->answers;
	run(r, name, REF_OK);
	printf("%-32s %3d logical %3d safe %5d partitions %2d minimum\n",
	name, a->logical, a->safe, a->partitions, a->minimum);
	if (a->logical != logical || a->safe != safe ||
	    a->partitions != partitions || a->minimum != minimum) {
		fprintf(stderr, "Expected logical=%d safe=%d partitions=%d minimum=%d\n",
		logical, safe, partitions, minimum);
		fail(r, __LINE__, "counts disagree");
	}
	if (shuffle)
		permute_declarations(r);
}

static void reject(Reference *r, const RefTrace *bad, unsigned mask, int line)
{
	RefVerdict verdict = ref_check(&r->answers, bad, mask);
	if (verdict != REF_WRONG_TRACE) {
		fprintf(stderr, "Corrupted trace mask=%u verdict=%d\n", mask, verdict);
		fail(r, line, "expected a trace mismatch");
	}
	++r->totals->faults;
}

#define REJECT(trace, mask) reject(r, &(trace), mask, __LINE__)

/* Isolate single-field faults. Keep multi-field edits explicit. */
#define REJECT_EDIT(source, mask, edit) \
	do {                                \
		RefTrace changed = (source);    \
		changed.edit;                   \
		REJECT(changed, mask);          \
	} while (0)

static void replacement(Reference *r)
{
	Case       *test    = &r->test;
	RefProgram *program = &test->program;
	RefAnswers *a       = &r->answers;
	r->alphabet         = "1B2";
	*test               = replacement_case();

	RefOperation *a1 = program->op, *a2 = program->op + 2;
	a1->batch_class = a2->batch_class = 'A';
	program->op[1].batch_class        = 'B';
	test->binding.cell[2][0]          = test->binding.cell[1][0];
	counts(r, "replacement, shared", 2, 1, 1, 3, true);
	const RefOrder *early = order(r, "B12");
	CHECK(!early->safe && ref_check(a, &early->trace, 1) == REF_UNSAFE);
	plans(r, "1B2", 3);
	life(r, early, 1, 0, 0, 3);
	life(r, early, 2, 0, 2, 7);

	test->binding.cell[2][0].allocation = 2;
	counts(r, "replacement, separate", 2, 2, 3, 2, true);
	const RefOrder *late = plans(r, "1B2", 3);
	early                = plans(r, "B12", 1);
	life(r, late, 1, 0, 0, 1);
	life(r, late, 2, 0, 4, 7);
	for (int i = 0; i < 2; ++i) {
		const RefOrder *o = &a->order[i];
		CHECK(o->trace.nevents == 2 && o->trace.noutputs == 1);
		check_event(r, o, 0, 1, 's', 7);
		check_event(r, o, 1, 3, 's', 9);
		check_cell(r, o->trace.output[0].cell[0], 2, 0, 2, 9);
		check_cell(r, o->trace.run[o == late ? 0 : 1].read[0][0][0], 1, 0, 0, 7);
		check_cell(r, o->trace.run[2].read[0][0][0], 2, 0, 2, 9);
	}
	CHECK(ref_check(a, &late->trace, 3) == REF_NONMINIMAL);
	CHECK(ref_check(a, &early->trace, 1) == REF_OK);
	CHECK(ref_check(a, &early->trace, 3) == REF_NONMINIMAL);
	CHECK(ref_check(a, &early->trace, 2) == REF_UNSUPPORTED);
	CHECK(early->blocked[2] == REF_MIXED_CLASSES);
	CHECK(early->blocked[0] == (REF_MIXED_CLASSES | REF_OVER_CAPACITY));
	CHECK(ref_check(a, &early->trace, 5) == REF_BAD_CUT);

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
	CHECK(ref_check(a, &candidate, 1) == REF_OK);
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
	program->npairs = 0;
	run(r, "unordered effects", REF_OK);
	CHECK(a->logical == 3 && ref_check(a, &candidate, 1) == REF_OK);
	program->npairs = 1;

	test->profile.capacity = 1;
	run(r, "capacity one", REF_OK);
	CHECK(a->minimum == 3 && a->partitions == 2);
	test->profile.capacity = 2;
	a2->before             = true;
	run(r, "break before A2", REF_OK);
	CHECK(a->minimum == 3 && a->partitions == 2);
	CHECK(ref_check(a, &order(r, "B12")->trace, 1) == REF_BAD_CUT);
	a2->before = false;

	program->version[0].entry[0] = 9;
	run(r, "equal input values", REF_OK);
	candidate                      = order(r, "B12")->trace;
	candidate.run[1].read[0][0][0] = candidate.run[2].read[0][0][0];
	REJECT(candidate, 1); /* Only the actual source changed. */
	candidate                                       = order(r, "B12")->trace;
	candidate.run[1].step.record[0].read[0].version = 2;
	REJECT(candidate, 1);
	test->binding.cell[2][0] = test->binding.cell[1][0];
	run(r, "equal values, shared", REF_OK);
	CHECK(!order(r, "B12")->safe);
	before(test, 2, 1);
	run(r, "forced overwrite", REF_UNSAFE);
	CHECK(a->logical == 1 && a->safe == 0 && a->partitions == 0);

	program->noutputs = a1->nevents = a2->nevents = 0;
	run(r, "no roots", REF_OK);
	const RefOrder *empty = order(r, "");
	CHECK(a->logical == 1 && a->safe == 1 && a->partitions == 1 && a->minimum == 0);
	CHECK(!empty->trace.nevents && !empty->trace.noutputs && !empty->trace.nsteps);
	CHECK(ref_check(a, &empty->trace, 0) == REF_OK);
	for (int v = 1; v <= REF_VERSIONS; ++v)
		for (int c = 0; c < REF_CELLS; ++c)
			life(r, empty, v, c, 0, 0);
}

static void effects(Reference *r)
{
	Case       *test = &r->test;
	RefAnswers *a    = &r->answers;
	r->alphabet      = "FDL";
	*test            = effects_case();

	RefOperation *f = test->program.op, *d = f + 1;
	d->batch_class = 'U';
	counts(r, "ordered effects, D omitted", 1, 1, 2, 1, true);
	const RefOrder *o = plans(r, "FL", 0);
	check_event(r, o, 0, 1, 'o', -1);
	check_event(r, o, 1, 3, 'c', -1);
	CHECK(o->trace.nevents == 2 && o->trace.noutputs == 0);
	life(r, o, 1, 0, 2, 2);
	life(r, o, 2, 0, 0, 0);
	d->before = d->after         = true;
	test->profile.unsupported[2] = true;
	run(r, "omitted breaks", REF_OK);
	plans(r, "FL", 0);
	f->after = true;
	run(r, "break after F", REF_OK);
	plans(r, "FL", 1);
	f->after = d->before = d->after = test->profile.unsupported[2] = false;
	test->program.npairs                                           = 1;
	run(r, "data alone through dead D", REF_OK);
	CHECK(a->logical == 2 && a->partitions == 4);
	o = plans(r, "LF", 0);
	life(r, o, 1, 0, 4, 4);
	check_event(r, o, 0, 3, 'c', -1);
	check_event(r, o, 1, 1, 'o', -1);
	RefTrace reversed    = o->trace;
	test->program.npairs = 2;
	run(r, "restore explicit chain", REF_OK);
	REJECT(reversed, 0);

	output(test, 10, 2, 1);
	counts(r, "ordered effects, u required", 1, 1, 1, 3, true);
	o = plans(r, "FDL", 3);
	life(r, o, 1, 0, 2, 3);
	life(r, o, 2, 0, 4, 7);
	check_cell(r, o->trace.run[1].read[0][0][0], 1, 0, 1, 4);
	check_cell(r, o->trace.output[0].cell[0], 2, 0, 2, 5);
	check_event(r, o, 0, 1, 'o', -1);
	check_event(r, o, 1, 3, 'c', -1);
	test->program.npairs     = 1;
	test->binding.cell[2][0] = test->binding.cell[1][0];
	run(r, "read then replace in D", REF_OK);
	CHECK(a->logical == 1);
	plans(r, "FDL", 3);
	output(test, 11, 1, 1);
	run(r, "both outputs share", REF_UNSAFE);
	life(r, order(r, "FDL"), 1, 0, 2, 7);
}

static void partial_order(Reference *r, const char *names, unsigned best, int last_x1, int write_y)
{
	const RefOrder *o = plans(r, names, best);
	const RefTrace *t = &o->trace;
	CHECK(t->nevents == 2 && t->noutputs == 1);
	life(r, o, 1, 0, 2, 9);
	life(r, o, 1, 1, 2, last_x1);
	life(r, o, 1, 2, 0, 0);
	life(r, o, 2, 0, 0, 0);
	life(r, o, 2, 1, write_y, 9);
	life(r, o, 2, 2, write_y, 9);
	check_cell(r, t->output[0].cell[0], 1, 0, 1, 4);
	check_cell(r, t->output[0].cell[1], 2, 1, 3, 8);
	check_cell(r, t->output[0].cell[2], 2, 2, 3, 9);
	int right = (int)(strchr(names, 'R') - names);
	int l     = (int)(strchr(names, 'L') - names);
	check_cell(r, t->run[right].read[0][0][1], 1, 1, 1, 5);
	CHECK(t->run[l].step.record[0].read[0].version == 2);
	check_cell(r, t->run[l].read[0][0][0], 1, 0, 1, 4);
	check_event(r, o, right < l ? 0 : 1, 4, 'o', 5);
	check_event(r, o, l < right ? 0 : 1, 5, 'l', 4);
}

static void partial(Reference *r)
{
	Case *test                      = &r->test;
	r->alphabet                     = "PQURL";
	*test                           = partial_replacement('o');
	test->program.op[3].batch_class = test->program.op[4].batch_class = 'A';

	RefBinding separate = test->binding;
	for (int c = 0; c < 3; ++c)
		test->binding.cell[2][c] = test->binding.cell[1][c];
	counts(r, "partial replacement, shared", 8, 3, 5, 3, true);
	partial_order(r, "PRUL", 7, 3, 6);
	partial_order(r, "PRLU", 5, 3, 8);
	partial_order(r, "PLRU", 5, 5, 8);
	CHECK(!order(r, "PURL")->safe && !order(r, "UPRL")->safe);
	RefTrace candidate = order(r, "PURL")->trace;
	CHECK(ref_check(&r->answers, &candidate, 2) == REF_UNSAFE);

	test->binding = separate;
	counts(r, "partial replacement, separate", 8, 8, 22, 2, true);
	CHECK(ref_check(&r->answers, &candidate, 2) == REF_OK);
	partial_order(r, "PURL", 2, 5, 4);
	plans(r, "UPRL", 2);
	plans(r, "PRUL", 7);
	plans(r, "PRLU", 5);
	plans(r, "UPLR", 2);
	plans(r, "PULR", 2);
	plans(r, "PLUR", 7);
	plans(r, "PLRU", 5);

	candidate.run[3].step.record[0].read[0].version = 1;
	REJECT(candidate, 2); /* Same resolved cell, wrong request. */
	candidate                           = order(r, "PURL")->trace;
	candidate.output[0].cell[0].version = 2;
	REJECT(candidate, 2);
}

static void possible(Reference *r)
{
	Case *test                           = &r->test;
	r->alphabet                          = "TR";
	*test                                = possible_case();
	test->program.op[0].batch_class      = 'T';
	test->program.op[0].event[0].payload = false;
	test->program.op[1].batch_class      = 'R';
	test->binding.cell[2][0]             = test->binding.cell[1][0];
	counts(r, "possible write, shared", 2, 1, 1, 2, true);
	const RefOrder *o = plans(r, "RT", 1);
	CHECK(!order(r, "TR")->safe);
	life(r, o, 1, 0, 0, 1);
	life(r, o, 3, 0, 2, 5);
	life(r, o, 2, 0, 4, 4);
	check_event(r, o, 0, 1, 't', -1);
	check_cell(r, o->trace.run[0].read[0][0][0], 1, 0, 0, 3);
	check_cell(r, o->trace.output[0].cell[0], 3, 0, 2, 3);
	test->binding.cell[2][0].allocation = 2;
	counts(r, "possible write, separate", 2, 2, 2, 2, true);
	plans(r, "RT", 1);
	o = plans(r, "TR", 1);
	life(r, o, 1, 0, 0, 3);
	life(r, o, 3, 0, 4, 5);
	life(r, o, 2, 0, 2, 2);
	check_event(r, o, 0, 1, 't', -1);
	check_cell(r, o->trace.run[1].read[0][0][0], 1, 0, 0, 3);
	check_cell(r, o->trace.output[0].cell[0], 3, 0, 2, 3);
	read_one(test, 2, 2, 1);
	run(r, "possible is undefined, separate", REF_INVALID);
	test->binding.cell[2][0] = test->binding.cell[1][0];
	run(r, "possible is undefined, shared", REF_INVALID);
	test->program.noutputs = 0;
	run(r, "undefined dead read", REF_INVALID);
}

static void writers(Reference *r)
{
	r->alphabet = "PQAB";
	r->test     = writers_case();
	counts(r, "two writers, shared", 6, 2, 2, 4, true);
	const RefOrder *o = plans(r, "PAQB", 7);
	check_event(r, o, 0, 3, 'e', 1);
	check_event(r, o, 1, 4, 'e', 2);
	life(r, o, 1, 0, 2, 3);
	life(r, o, 2, 0, 6, 7);
	o = plans(r, "QBPA", 7);
	check_event(r, o, 0, 4, 'e', 2);
	check_event(r, o, 1, 3, 'e', 1);
	life(r, o, 1, 0, 6, 7);
	life(r, o, 2, 0, 2, 3);
	CHECK(!order(r, "PQAB")->safe && !order(r, "QPBA")->safe);
	r->test.binding.cell[2][0].allocation = 2;
	counts(r, "two writers, separate", 6, 6, 18, 2, true);
	plans(r, "PAQB", 7);
	plans(r, "QBPA", 7);
	plans(r, "PQBA", 2);
	plans(r, "QPAB", 2);
	plans(r, "QPBA", 2);
	o = plans(r, "PQAB", 2);
	check_event(r, o, 0, 3, 'e', 1);
	check_event(r, o, 1, 4, 'e', 2);
	life(r, o, 1, 0, 2, 5);
	life(r, o, 2, 0, 4, 7);
}

static void repeated(Reference *r)
{
	Case       *test = &r->test;
	RefAnswers *a    = &r->answers;
	r->alphabet      = "S";
	*test            = repeated_case(0);

	RefOperation *s = test->program.op;
	s->batch_class  = 'S';
	counts(r, "repeated input", 1, 1, 3, 2, true);
	const RefOrder *o = order(r, "S");
	life(r, o, 1, 0, 0, 1);
	life(r, o, 1, 1, 0, 1);
	life(r, o, 2, 0, 2, 3);
	CHECK(o->trace.nevents == 1);
	check_event(r, o, 0, 1, 'm', 8);
	const RefTrace good = o->trace;
	check_cell(r, good.output[0].cell[0], 2, 0, 1, 8);
	for (int i = 0; i < 3; ++i) {
		RefRecord rec = good.run[0].step.record[i];
		CHECK(rec.ordinal == i && rec.local == i && rec.label == 41);
		int index = i == 2;
		check_cell(r, good.run[0].read[i][0][index], 1, index, 0, index ? 8 : 4);
	}
	CHECK(ref_check(a, &good, 0) == REF_UNSUPPORTED);
	CHECK(ref_check(a, &good, 1) == REF_OK);
	CHECK(ref_check(a, &good, 2) == REF_OK);
	CHECK(ref_check(a, &good, 3) == REF_NONMINIMAL);
	CHECK(ref_check(a, &good, REF_MASKS) == REF_BAD_CUT);

	/* Drop the duplicate, keeping the maximum and exit exactly intact. */
	RefTrace bad = good;
	--bad.run[0].step.nrecords;
	bad.run[0].step.record[1] = good.run[0].step.record[2];
	bad.run[0].read[1][0][1]  = good.run[0].read[2][0][1];
	REJECT(bad, 1);
	REJECT_EDIT(good, 1, run[0].step.record[1] = good.run[0].step.record[0]);
	REJECT_EDIT(good, 2, run[0].step.record[2].local = 0);
	bad                      = good;
	bad.event[bad.nevents++] = good.event[0];
	REJECT(bad, 1);
	REJECT_EDIT(good, 1, run[0].step.record[1].ordinal = 0);
	REJECT_EDIT(good, 1, run[0].step.record[0].label++);
	REJECT_EDIT(good, 1, run[0].step.record[0].constant++);
	REJECT_EDIT(good, 1, run[0].read[0][0][0].value++);
	REJECT_EDIT(good, 1, run[0].result[0][0]++);
	REJECT_EDIT(good, 1, run[0].step.write[0].guaranteed = 0);
	REJECT_EDIT(good, 1, event[0].value++);

	s->splits = 0;
	run(r, "splitting forbidden", REF_UNSUPPORTED);
	CHECK(a->safe == 1 && a->partitions == 0);
	CHECK(ref_check(a, &good, 1) == REF_BAD_CUT);
	CHECK(ref_check(a, &good, 0) == REF_UNSUPPORTED);
	s->splits = 1;
	run(r, "only gap after zero", REF_OK);
	CHECK(a->partitions == 1 && ref_check(a, &good, 2) == REF_BAD_CUT);
	s->splits           = 3;
	test->profile.carry = false;
	run(r, "no snapshot across batches", REF_UNSUPPORTED);
	CHECK(ref_check(a, &good, 1) == REF_UNSUPPORTED);
	CHECK(order(r, "S")->blocked[1] == REF_NO_SNAPSHOT);
	CHECK(order(r, "S")->blocked[0] == REF_OVER_CAPACITY);
	test->profile.capacity = 3;
	run(r, "fits without carrying", REF_OK);
	CHECK(a->minimum == 1 && a->partitions == 1);
	test->profile.carry = true;
	run(r, "capacity three", REF_OK);
	CHECK(a->minimum == 1 && a->partitions == 4);
	test->profile.unsupported[1] = true;
	run(r, "unsupported operation", REF_UNSUPPORTED);
	CHECK(order(r, "S")->blocked[0] == REF_NO_OPERATION);
	test->profile.unsupported[1]    = false;
	test->profile.binding_supported = false;
	run(r, "unsupported placement", REF_UNSUPPORTED);
	CHECK(order(r, "S")->blocked[0] == REF_NO_BINDING);
	CHECK(a->safe == 1);
}

static void regions(Reference *r)
{
	Case       *test    = &r->test;
	RefProgram *program = &test->program;
	RefAnswers *a       = &r->answers;
	r->alphabet         = "PQTR";
	*test               = regions_case(6, false);
	for (int i = 0; i < 4; ++i)
		program->op[i].batch_class = 'A';
	run(r, "multiple writers, slots, outputs and events", REF_OK);
	CHECK(a->logical == 2 && a->minimum == 2 && a->partitions == 6);
	permute_declarations(r);
	const RefTrace good = order(r, "PQR")->trace;
	CHECK(order(r, "QPR")->safe && good.nevents == 2 && good.noutputs == 2);
	CHECK(good.event[0].effect.kind == 'a' && good.event[1].effect.kind == 'b');
	CHECK(good.event[1].ordinal == 1 && good.event[1].value == 7);
	check_cell(r, good.run[2].read[0][0][1], 1, 1, 2, 5);
	for (int k = 0; k < 3; ++k) {
		check_cell(r, good.run[2].read[0][k][0], 1, 0, 1, 2);
		check_cell(r, good.run[2].read[0][k][2], 1, 2, 1, 7);
	}
	for (int i = 0; i < 2; ++i)
		check_cell(r, good.output[i].cell[0], 6, 0, 4, 7);
	REJECT_EDIT(good, 1, run[2].step.record[0].nreads--);
	REJECT_EDIT(good, 1, run[2].read[0][2][2].index = 0);
	REJECT_EDIT(good, 1, run[0].step.parameter[0]++);
	REJECT_EDIT(good, 1, event[1].ordinal = 0);
	REJECT_EDIT(good, 1, output[1] = good.output[0]);
	REJECT_EDIT(good, 1, run[0].step.write[1] = good.run[0].step.write[0]);
}

static void invalid_edit(Reference *r, const RefProgram *base, const char *name)
{
	run(r, name, REF_INVALID);
	r->test.program = *base;
}

static void invalid(Reference *r)
{
	Case       *test           = &r->test;
	RefProgram *program        = &test->program;
	r->alphabet                = "PQ";
	*test                      = start(2, 2);
	program->version[0].extent = program->version[1].extent = 2;
	literal(test, 1, 1, 1, 0);
	literal(test, 2, 2, 1, 0);
	RefOperation *p = program->op, *q = p + 1;
	p->batch_class = 'P';
	q->batch_class = 'Q';
	run(r, "unrequested gaps, no roots", REF_OK);
	const RefProgram base = *program;

	before(test, 1, 2);
	before(test, 2, 1);
	invalid_edit(r, &base, "dead explicit cycle");
	before(test, 2, 2);
	invalid_edit(r, &base, "explicit self edge");
	read_one(test, 1, 2, 1);
	read_one(test, 2, 1, 1);
	invalid_edit(r, &base, "dead data cycle");
	read_one(test, 1, 2, 1);
	before(test, 1, 2);
	invalid_edit(r, &base, "mixed cycle");
	read_one(test, 1, 1, 1);
	invalid_edit(r, &base, "self read");
	program->version[0].parent = 2;
	program->version[1].parent = 1;
	invalid_edit(r, &base, "dead parent cycle");
	program->version[0].parent = 2;
	program->version[1].extent = 1;
	invalid_edit(r, &base, "different parent extent");
	program->version[0].parent = 3;
	invalid_edit(r, &base, "missing parent");
	read_one(test, 2, 1, 2);
	invalid_edit(r, &base, "dead read in a gap");
	output(test, 1, 2, 3);
	invalid_edit(r, &base, "missing exit cell");
	read_one(test, 2, 1, 4);
	invalid_edit(r, &base, "read outside extent");
	read_one(test, 2, 3, 1);
	invalid_edit(r, &base, "missing read version");
	before(test, 1, 2);
	p->step.write[0].guaranteed      = 0;
	q->step.write[q->step.nwrites++] = (RefWrite){1, 1, 0};
	invalid_edit(r, &base, "ordered overlapping possible writes");
	p->step.write[0].guaranteed = 3;
	invalid_edit(r, &base, "guarantee beyond possible");
	q->step.write[0].possible = 5;
	invalid_edit(r, &base, "possible outside extent");
	program->version[0].imported = true;
	invalid_edit(r, &base, "write into import");
	q->step.nwrites = 0;
	invalid_edit(r, &base, "produced version without writes");
	p->step.name = 2;
	invalid_edit(r, &base, "duplicate operation");
	program->version[0].name = 2;
	invalid_edit(r, &base, "duplicate version");
	output(test, 4, 1, 1);
	output(test, 4, 2, 1);
	invalid_edit(r, &base, "duplicate output");
	before(test, 1, 0);
	invalid_edit(r, &base, "missing order endpoint");
	p->step.record[0].ordinal = 1;
	invalid_edit(r, &base, "record ordinal");
	p->step.nrecords = 0;
	invalid_edit(r, &base, "missing empty record");
	p->splits = 1;
	invalid_edit(r, &base, "split at end");
	p->step.function = REF_MAXIMUM;
	invalid_edit(r, &base, "maximum of nothing");
	p->step.function = (RefFunction)42;
	invalid_edit(r, &base, "unknown function");
	read_one(test, 2, 1, 1);
	q->step.record[0].read[1] = (RefSelection){1, 1};
	q->step.record[0].nreads  = 2;
	invalid_edit(r, &base, "scalar add with repeated input");
}

static void storage(Reference *r)
{
	Case       *test    = &r->test;
	RefProgram *program = &test->program;
	RefAnswers *a       = &r->answers;
	r->alphabet         = "";
	*test               = start(1, 0);
	program->version[0] = (RefVersion){.name = 1, .extent = 2, .imported = true, .entry = {7, 7}};
	output(test, 1, 1, 1);
	output(test, 2, 1, 1);
	test->binding.cell[1][1].allocation = 0;
	run(r, "import only, unused cell unbound", REF_OK);
	CHECK(a->logical == 1 && a->partitions == 1 && a->minimum == 0);

	const RefOrder *o = order(r, "");
	life(r, o, 1, 0, 0, 1);
	life(r, o, 1, 1, 0, 0);
	check_cell(r, o->trace.output[1].cell[0], 1, 0, 0, 7);
	program->output[1].select.region = 2;
	run(r, "used import unbound", REF_UNSAFE);
	test->binding.cell[1][1] = test->binding.cell[1][0];
	run(r, "colliding imports with equal values", REF_UNSAFE);

	r->alphabet                = "W";
	*test                      = start(1, 1);
	program->version[0].extent = 2;
	event(test, 1, 'e');
	literal(test, 1, 1, 3, 0);
	RefOperation *w          = program->op;
	w->event[0].payload      = false;
	test->binding.cell[1][1] = test->binding.cell[1][0];
	run(r, "equal unread definitions at one instant", REF_UNSAFE);
	life(r, order(r, "W"), 1, 0, 2, 2);
	life(r, order(r, "W"), 1, 1, 2, 2);
	w->step.write[0].guaranteed = 1;
	run(r, "simultaneous definition and clobber", REF_UNSAFE);
	test->binding.cell[1][1].offset = 1;
	output(test, 1, 1, 1);
	run(r, "partial guarantee on separate offsets", REF_OK);
	life(r, order(r, "W"), 1, 0, 2, 3);
	life(r, order(r, "W"), 1, 1, 2, 2);
	test->binding.cell[1][1].allocation = 0;
	run(r, "possible write unbound", REF_UNSAFE);
	program->output[0].select.region = 3;
	test->profile.binding_supported  = false;
	run(r, "undefined output before binding or profile", REF_INVALID);
}

static void bounds(Reference *r)
{
	Case       *test    = &r->test;
	RefProgram *program = &test->program;
	RefAnswers *a       = &r->answers;
	r->alphabet         = "ABCDE";
	*test               = start(1, 5);
	program->version[0] = (RefVersion){.name = 1, .extent = 1, .imported = true, .entry = {6}};

	RefOperation *first  = program->op;
	first->step.function = REF_MAXIMUM;
	first->step.nrecords = 4;
	for (int i = 0; i < 4; ++i)
		first->step.record[i] = (RefRecord){.ordinal = i, .nreads = 1, .read = {{1, 1}}};
	first->splits = 7;
	for (int i = 0; i < 5; ++i) {
		event(test, i + 1, 'a' + i);
		program->op[i].batch_class      = 'X';
		program->op[i].event[0].payload = i == 0;
	}
	test->profile.capacity = 8;
	counts(r, "all masks, five live steps", 120, 120, 120 * 128, 1, false);
	for (int i = 0; i < a->logical; ++i) {
		const RefOrder *o = &a->order[i];
		CHECK(o->partitions == 128 && o->minimum == 1);
		CHECK(ref_check(a, &o->trace, 127) == REF_NONMINIMAL);
	}
	/* Eight records have 34 tilings of lengths one and two. The unique
	 * four-batch tiling cuts after records 1, 3 and 5, even inside A. */
	test->profile.capacity = 2;
	counts(r, "capacity two, eight records", 120, 120, 120 * 34, 4, false);
	for (int i = 0; i < a->logical; ++i) {
		const RefOrder *o = &a->order[i];
		CHECK(o->partitions == 34 && o->minimum == 4);
		CHECK(ref_check(a, &o->trace, 42) == REF_OK);
	}
	test->profile.carry = false;
	run(r, "four-record step without carry", REF_UNSUPPORTED);
	CHECK(a->safe == 120);
	test->profile.carry = true;
	first->before = first->after = true;
	run(r, "both ends of a split step", REF_OK);
	const RefOrder *o = order(r, "BACDE");
	CHECK(o->minimum == 5 && ref_check(a, &o->trace, 42) == REF_BAD_CUT);
	CHECK(ref_check(a, &o->trace, 85) == REF_NONMINIMAL);

	RefOperation *b  = &program->op[1];
	b->step          = first->step;
	b->step.name     = 2;
	b->step.nrecords = 2;
	run(r, "nine records", REF_LIMIT);
	program->nops = REF_OPS + 1;
	run(r, "operation count exceeds array", REF_LIMIT);
}

int main(int argc, char **argv)
{
	Reference *r = malloc(sizeof(*r));
	if (!r)
		return EXIT_FAILURE;
	Totals totals = {0};
	r->totals     = &totals;
	r->executable = argv[0];
	r->workers = r->permutation = 0;
	const struct {
		const char *name;
		void (*test)(Reference *);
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
		r->group = groups[i].name;
		if (argc > 2 || (argc == 2 && strcmp(r->group, argv[1])))
			continue;
		groups[i].test(r);
		++ran;
	}
	free(r);
	if (!ran) {
		fprintf(stderr, "Usage: %s [group]\n", argv[0]);
		return EXIT_FAILURE;
	}
	printf("Passed %d groups, %u declaration and worker layouts, %u rejected trace faults\n",
	ran, totals.permutations, totals.faults);
	return EXIT_SUCCESS;
}
