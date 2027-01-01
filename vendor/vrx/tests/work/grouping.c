#include "check.h"
#include "blocks.h"
#include "../../src/work/prefix.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Rank complete feasible masks without examining any grouping inputs.
 * Among minima, prefer zero at the first differing gap (low bit first). */
unsigned latest_cuts(const RefOrder *order)
{
	unsigned best = REF_MASKS, rank = REF_MASKS;
	for (unsigned mask = 0; mask < REF_MASKS; ++mask) {
		if (order->cuts[mask] != REF_OK)
			continue;
		int      batches = order->trace.nsteps != 0;
		unsigned key     = 0;
		for (unsigned bit = 1; bit < REF_MASKS; bit <<= 1) {
			bool cut = (mask & bit) != 0;
			batches += cut;
			key = 2 * key + cut;
		}
		if (batches == order->minimum && key < rank) {
			best = mask;
			rank = key;
		}
	}
	return best;
}

/* This test domain takes maxima over pairs of repeated reads. Operation
 * i writes version i+1, emits event i and supplies exit i. The ordinal
 * determines the cell, local index and constant. All locations are distinct. */
typedef struct {
	int    name;
	size_t records;
	int    batch_class;
	bool   before, after;
} Operation;

static const unsigned entry[] = {4, 8};

static Case explicit_case(const Operation ops[], const unsigned gaps[], int n, RefProfile profile)
{
	Case        t = {.profile = profile};
	RefProgram *p = &t.program;
	p->nops = p->noutputs = n;
	p->nversions          = n + 1;
	p->version[0]         = (RefVersion){.name = 1, .extent = 2, .imported = true, .entry = {entry[0], entry[1]}};
	t.binding.cell[1][0]  = (RefLocation){1, 0};
	t.binding.cell[1][1]  = (RefLocation){1, 1};
	for (int i = 0; i < n; ++i) {
		Operation op = ops[i];
		int       id = op.name, v = id + 1;
		p->version[i + 1]    = (RefVersion){.name = v, .extent = 1};
		t.binding.cell[v][0] = (RefLocation){v, 0};
		p->output[i]         = (RefOutput){id, {v, 1}};
		RefOperation *a      = p->op + i;
		*a                   = (RefOperation){.batch_class = op.batch_class, .before = op.before, .after = op.after, .splits = gaps[i], .nevents = 1, .event = {{id, true}}};
		a->step              = (RefStep){.name = id, .function = REF_MAXIMUM, .nrecords = op.records, .nwrites = 1, .write = {{v, 1, 1}}};
		for (int j = 0; j < (int)op.records; ++j)
			a->step.record[j] = (RefRecord){j, id, j, 100u * id + j, 1, {{1, 1u << (j / 2)}}};
		if (i)
			p->pair[p->npairs++] = (RefPair){ops[i - 1].name, id};
	}
	return t;
}

/* One index per indivisible record span, stored as its exclusive end
 * in the concatenation. Setup reserves the record count as an upper
 * bound, so it only has to discover the permitted gaps once. */
typedef struct {
	size_t gaps, writes, bytes, allocations, visits, calls;
} Cost;

static size_t *indices(size_t n, Cost *cost)
{
	if (!n)
		return NULL;
	cost->bytes   = n * sizeof(size_t);
	size_t *order = malloc(cost->bytes);
	CHECK(order);
	++cost->allocations;
	return order;
}

static bool indexed_records(Fixed f, const Case *t, Cost *cost, work_plan *out)
{
	const work_program *p       = f.program;
	size_t              records = 0;
	for (size_t i = 0; i < p->operation_count; ++i)
		records += p->operations[i].record_count;
	size_t *end  = indices(records, cost);
	size_t  base = 0, spans = 0;
	for (size_t i = 0; i < p->operation_count; ++i) {
		const work_operation *op = p->operations + i;
		if (t->profile.carry)
			for (size_t r = 1; r < op->record_count; ++r) {
				++cost->gaps;
				if (op->records[r - 1].split_after)
					end[spans++] = base + r;
			}
		base += op->record_count;
		end[spans++] = base;
	}
	cost->writes = spans;

	work_prefix prefix = {0};
	size_t      first = 0, k = 0;
	base = 0;
	for (size_t i = 0; i < p->operation_count; ++i) {
		const work_operation *op    = p->operations + i;
		size_t                limit = base + op->record_count;
		while (first < limit) {
			CHECK(k < spans);
			size_t next = end[k++];
			++cost->visits;
			work_run run = {1, next - first, t->program.op[i].batch_class,
			first == base && op->break_before, next == limit && op->break_after};
			++cost->calls;
			if (!work_prefix_take(&prefix, t->profile.capacity, &run)) {
				CHECK(f.diagnostic.first == op->id && f.diagnostic.second == run.width);
				free(end);
				return false;
			}
			CHECK(prefix.batches <= REF_TOTAL);
			work_batch *b = out->batches + prefix.batches - 1;
			if (!b->count)
				*b = (work_batch){first, 0, run.batch_class};
			b->count = next - b->first;
			first    = next;
		}
		base = limit;
	}
	CHECK(k == spans);
	free(end);
	out->batch_count = prefix.batches;
	return true;
}

/* Native compact input and output. A slice references its actual run
 * and offset, even when it shares a batch with another operation. */
typedef struct {
	const Operation *op;
	size_t           first, units, width;
} Run;

typedef struct {
	const Run *run;
	size_t     offset, count, batch;
} Slice;

typedef struct {
	Slice  slices[REF_TOTAL];
	size_t count, batches;
} Stream;

/* Fixture construction only. Equal consecutive widths share one run.
 * Without snapshot support the entire operation is a single unit. */
static size_t encode(const Operation ops[], const unsigned gaps[], int n, bool carry, Run runs[])
{
	size_t count = 0;
	for (int i = 0; i < n; ++i) {
		size_t first = 0, records = ops[i].records;
		for (size_t end = 1; end <= records; ++end) {
			if (end != records && !(carry && (gaps[i] & (1u << (end - 1)))))
				continue;
			size_t width = end - first;
			if (first && runs[count - 1].width == width)
				++runs[count - 1].units;
			else
				runs[count++] = (Run){ops + i, first, 1, width};
			first = end;
		}
	}
	return count;
}

static bool scan(const Run runs[], const size_t order[], size_t n, size_t capacity, Stream *out, Cost *cost)
{
	work_prefix prefix = {0};
	for (size_t i = 0; i < n; ++i) {
		const Run *r = runs + (order ? order[i] : i);
		++cost->visits;
		const Operation *op     = r->op;
		work_run         run    = {r->units, r->width, op->batch_class, !r->first && op->before,
		           r->first + r->units * r->width == op->records && op->after};
		size_t           offset = 0;
		while (run.units) {
			++cost->calls;
			size_t count = work_prefix_take(&prefix, capacity, &run);
			if (!count)
				return false;
			CHECK(out->count < REF_TOTAL);
			out->slices[out->count++] = (Slice){r, offset, count, prefix.batches};
			offset += count;
		}
	}
	out->batches = prefix.batches;
	return true;
}

/* Decode only the compact stream. The bounded observation submitted to
 * ref_check is the sole expansion. Carry the maximum across batch cuts. */
static Replay decode(const Stream *stream)
{
	Replay    result = {0};
	RefTrace *trace  = &result.trace;
	size_t    flat = 0, batch = 0;
	for (size_t i = 0; i < stream->count; ++i) {
		Slice      s = stream->slices[i];
		const Run *r = s.run;
		CHECK(s.count && s.offset + s.count <= r->units * r->width);
		if (s.batch != batch) {
			CHECK(s.batch == batch + 1);
			if (batch)
				result.cuts |= 1u << (flat - 1);
			batch = s.batch;
		}
		CHECK(trace->nsteps < REF_OPS);
		RefExecution *exec = trace->run + trace->nsteps;
		RefStep      *step = &exec->step;
		int           id = r->op->name, v = id + 1;
		if (!step->nrecords) {
			step->name     = id;
			step->function = REF_MAXIMUM;
		}
		CHECK(step->name == id);
		unsigned *value = &exec->result[0][0];
		for (size_t j = 0; j < s.count; ++j) {
			CHECK(flat < REF_TOTAL && step->nrecords < REF_RECORDS);
			int ordinal = (int)(r->first + s.offset + j), cell = ordinal / 2;
			int at                  = step->nrecords++;
			step->record[at]        = (RefRecord){ordinal, id, ordinal, 100u * id + ordinal, 1, {{1, 1u << cell}}};
			exec->read[at][0][cell] = (RefCell){1, cell, 0, entry[cell]};
			if (entry[cell] > *value)
				*value = entry[cell];
			++flat;
		}
		if ((size_t)step->nrecords == r->op->records) {
			step->write[step->nwrites++]   = (RefWrite){v, 1, 1};
			trace->event[trace->nevents++] = (RefEvent){id, 0, {id, true}, *value};
			RefExit *exit                  = trace->output + trace->noutputs++;
			exit->request                  = (RefOutput){id, {v, 1}};
			exit->cell[0]                  = (RefCell){v, 0, id, *value};
			++trace->nsteps;
		}
	}
	CHECK(batch == stream->batches);
	return result;
}

/* The indexed fixture starts in reverse physical order. Both inputs
 * are constructed before traversal. Only the order vector is setup. */
static bool indexed_runs(const Run reversed[], size_t n, size_t capacity, Stream *out, Cost *cost)
{
	size_t *order = indices(n, cost);
	for (size_t i = 0; i < n; ++i)
		order[cost->writes++] = n - i - 1;
	bool ok = scan(reversed, order, n, capacity, out, cost);
	free(order);
	return ok;
}

static void verify(const RefAnswers *a, Replay actual, size_t batches, unsigned cuts)
{
	CHECK(!actual.stale && actual.cuts == cuts);
	CHECK(batches == (size_t)a->minimum);
	CHECK(ref_check(a, &actual.trace, actual.cuts) == REF_OK);
}

static void report(const char *layout, Cost cost)
{
	printf("%s: gap checks=%zu index writes=%zu bytes=%zu allocations=%zu visits=%zu prefix calls=%zu\n",
	layout, cost.gaps, cost.writes, cost.bytes, cost.allocations, cost.visits, cost.calls);
}

/* Return the checked mask or REF_MASKS for no feasible partition. */
static unsigned compare(const Operation ops[], const unsigned gaps[], int n, RefProfile profile, unsigned number)
{
	Case              t    = explicit_case(ops, gaps, n, profile);
	Fixed             f    = compile_fixed(&t, number);
	const RefAnswers *a    = f.answers;
	bool              ok   = a->verdict == REF_OK;
	unsigned          cuts = latest_cuts(a->order);
	CHECK(ok == (cuts != REF_MASKS));

	/* The indexed scan replaces only the batches in the executable
	 * plan. It must also decide feasibility when there is no plan. */
	work_batch batches[REF_TOTAL] = {0};
	work_plan  indexed            = *f.plan;
	indexed.batches               = batches;
	Cost records = {0}, direct = {0}, indirect = {0};
	CHECK(indexed_records(f, &t, &records, &indexed) == ok);

	Run    runs[REF_TOTAL], reversed[REF_TOTAL];
	size_t count = encode(ops, gaps, n, profile.carry, runs);
	for (size_t i = 0; i < count; ++i)
		reversed[count - 1 - i] = runs[i];
	Stream flat = {0}, via = {0};
	CHECK(scan(runs, NULL, count, profile.capacity, &flat, &direct) == ok);
	CHECK(indexed_runs(reversed, count, profile.capacity, &via, &indirect) == ok);
	CHECK(records.allocations == (n != 0) && indirect.allocations == (n != 0));
	CHECK(indirect.bytes == count * sizeof(size_t) && indirect.writes == count);
	CHECK(direct.visits == indirect.visits && direct.calls == indirect.calls);
	if (!ok) {
		CHECK(a->minimum == -1 && !a->partitions);
		return REF_MASKS;
	}
	CHECK(records.visits == records.writes && records.calls == records.visits);
	CHECK(direct.visits == count && direct.calls == flat.count);
	verify(a, execute(f.plan), f.plan->batch_count, cuts);
	verify(a, execute(&indexed), indexed.batch_count, cuts);
	for (size_t b = 0; b < indexed.batch_count; ++b)
		CHECK(indexed.batches[b].batch_class == f.plan->batches[b].batch_class);
	verify(a, decode(&flat), flat.batches, cuts);
	verify(a, decode(&via), via.batches, cuts);

	if (n == 2 && gaps[0] == 7 && gaps[1] == 7 && profile.carry &&
	    !ops[0].after && !ops[1].before && ops[0].batch_class == ops[1].batch_class) {
		if (profile.capacity == 3) {
			/* 2+3+3 also minimizes the count, with different cuts. */
			CHECK(cuts == 36 && a->minimum == 3 && a->order->cuts[18] == REF_OK);
			CHECK(records.gaps == 6 && records.calls == 8 && direct.visits == 2 && direct.calls == 4);
			report("indexed records", records);
			report("direct runs", direct);
			report("indexed runs", indirect);
		}
		if (profile.capacity == 1) {
			/* Repeat ordinal zero in place of one. The read, result,
			 * effects, exit and cut mask all stay the same. */
			flat.slices[1].offset = 0;
			Replay fault          = decode(&flat);
			CHECK(ref_check(a, &fault.trace, fault.cuts) == REF_WRONG_TRACE);
		}
	}
	return cuts;
}

/* Beyond the oracle. One run, wider than a size_t array could index
 * in bytes, must need only three output slices and a single visit. */
static void large_run(void)
{
	size_t    units = SIZE_MAX / 2, capacity = units;
	Operation op   = {1, 2 * units, 0, true, true};
	Run       run  = {&op, 0, units, 2};
	Stream    flat = {0}, via = {0};
	Cost      direct = {0}, indirect = {0};
	CHECK(scan(&run, NULL, 1, capacity, &flat, &direct));
	CHECK(indexed_runs(&run, 1, capacity, &via, &indirect));
	CHECK(direct.visits == 1 && indirect.visits == 1 && direct.calls == 3 && indirect.calls == 3);
	size_t        width     = capacity - 1;
	const Stream *streams[] = {&flat, &via};
	for (int i = 0; i < 2; ++i) {
		const Stream *s = streams[i];
		CHECK(s->batches == 3 && s->count == 3);
		for (size_t j = 0; j < 3; ++j) {
			Slice slice = s->slices[j];
			CHECK(slice.run == &run && slice.batch == j + 1 && slice.offset == j * width);
			CHECK(slice.count == (j == 2 ? 2 : width));
		}
	}
	printf("large run: records=%zu capacity=%zu visits=1 slices=3 prefix=%zu B run cursor=%zu B\n",
	op.records, capacity, sizeof(work_prefix), sizeof(work_run));
}

void check_grouping(void)
{
	/* A required chain fixes the order, including for the production
	 * policy. Reverse names exercise its existing order vector. */
	Operation ops[]   = {{2, 4, 0, true, false}, {1, 4, 0, false, true}};
	unsigned  gaps[2] = {0};
	unsigned  passed = 0, total = 8 * 8 * 4 * 2 * 2 * 9;
	for (unsigned i = 0; i < total; ++i) {
		gaps[0]            = i & 7;
		gaps[1]            = (i >> 3) & 7;
		ops[0].after       = (i & 64) != 0;
		ops[1].before      = (i & 128) != 0;
		ops[1].batch_class = (i & 256) != 0;
		RefProfile profile = {.capacity = i / 1024, .carry = (i & 512) != 0, .binding_supported = true};
		passed += compare(ops, gaps, 2, profile, i) != REF_MASKS;
	}
	CHECK(passed == 5720);
	printf("fixed grouping: %u profiles, %u feasible, %u rejected, four traversals\n", total, passed, total - passed);

	/* The A vertices cannot form a block in this resolved DAG. Leave
	 * the intervening B in place even with room for all three. */
	Partition  chain = {{3, 2, {{0, 1}, {1, 2}}}, 2, {0, 1, 0}};
	BlockCheck block = check_blocks(&chain);
	CHECK(block.orders == 1 && !block.contiguous);
	Operation  aba[]   = {{1, 1, 0, false, false}, {2, 1, 1, false, false}, {3, 1, 0, false, false}};
	unsigned   none[]  = {0, 0, 0};
	RefProfile profile = {.capacity = 3, .binding_supported = true};
	CHECK(compare(aba, none, 3, profile, total) == 3);
	profile.capacity = 0;
	CHECK(compare(NULL, NULL, 0, profile, total + 1) == 0);

	/* The smallest irregular permission cannot be encoded by a
	 * single flag. All gaps change the cut. No gaps reject the step. */
	Operation three  = {1, 3, 0, false, false};
	profile.capacity = 2;
	profile.carry    = true;
	CHECK(compare(&three, (unsigned[]){1}, 1, profile, total + 2) == 1);
	CHECK(compare(&three, (unsigned[]){3}, 1, profile, total + 3) == 2);
	CHECK(compare(&three, none, 1, profile, total + 4) == REF_MASKS);
	large_run();
}
