#include "check.h"
#include "fixtures.h"
#include "blocks.h"
#include "../../src/work/scheduling/runs.h"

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
	int      name;
	size_t   records;
	int      batch_class;
	bool     before, after;
	unsigned gaps;
} Operation;

static const unsigned entry[] = {4, 8};

static Case explicit_case(const Operation ops[], int n, RefProfile profile)
{
	Case t    = start(n + 1, n);
	t.profile = profile;

	RefProgram *p = &t.program;
	p->version[0] = (RefVersion){.name = 1, .extent = 2, .imported = true, .entry = {entry[0], entry[1]}};
	for (int i = 0; i < n; ++i) {
		Operation op = ops[i];
		int       id = op.name, v = id + 1;
		p->version[i + 1].name = v;
		output(&t, id, v, 1);
		RefOperation *a = p->op + i;
		*a              = (RefOperation){.batch_class = op.batch_class, .before = op.before, .after = op.after, .splits = op.gaps, .nevents = 1, .event = {{id, true}}};
		a->step         = (RefStep){.name = id, .function = REF_MAXIMUM, .nrecords = op.records, .nwrites = 1, .write = {{v, 1, 1}}};
		for (int j = 0; j < (int)op.records; ++j)
			a->step.record[j] = (RefRecord){j, id, j, 100u * id + j, 1, {{1, 1u << (j / 2)}}};
		if (i)
			before(&t, ops[i - 1].name, id);
	}
	return t;
}

/* One index per indivisible record span, stored as its exclusive end
 * in the concatenation. Setup reserves the record count as an upper
 * bound, so it only has to discover the permitted gaps once. */
typedef struct {
	size_t gaps, writes, bytes, allocations, visits, slices;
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
static size_t encode(const Operation ops[], int n, bool carry, Run runs[])
{
	size_t count = 0;
	for (int i = 0; i < n; ++i) {
		size_t first = 0, records = ops[i].records;
		for (size_t end = 1; end <= records; ++end) {
			if (end != records && !(carry && (ops[i].gaps & (1u << (end - 1)))))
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

/* Both indexed spans and compact runs supply input facts to Work.
 * Reconstruct compact slices only from the returned ranges. */
typedef struct {
	const Run          *runs;
	const size_t       *order;
	Cost               *cost;
	const work_program *program;
	const Operation    *ops;
	size_t              op, base;
} work_input;

typedef size_t work_key;
typedef struct {
	const work_input *input;
	Stream           *stream;
	work_plan        *plan;
	size_t            records;
} work_sink;

static const Run *run_at(const work_input *input, size_t i)
{
	return input->runs + (input->order ? input->order[i] : i);
}

static inline bool work_next(work_input *input, size_t i, size_t offset, work_key *key, work_run *run)
{
	CHECK(!offset);
	++input->cost->visits;
	if (input->runs) {
		const Run       *r  = run_at(input, i);
		const Operation *op = r->op;
		*key                = op->batch_class;
		*run                = (work_run){r->units * r->width, r->width, !r->first && op->before,
		               r->first + r->units * r->width == op->records && op->after, false};
	} else {
		size_t                first = i ? input->order[i - 1] : 0;
		size_t                end   = input->order[i];
		const work_operation *op    = input->program->operations + input->op;
		if (first == input->base + op->record_count) {
			input->base = first;
			++input->op;
			++op;
		}
		*key = input->ops[input->op].batch_class;
		*run = (work_run){end - first, end - first, first == input->base && op->break_before,
		end == input->base + op->record_count && op->break_after, false};
	}
	return true;
}

static inline bool work_equal(const work_input *input, work_key a, work_key b)
{
	(void)input;
	return a == b;
}

static inline bool work_accept(work_sink *out, work_key key, work_range batch)
{
	out->input->cost->slices += batch.end - batch.first;
	if (out->plan) {
		work_plan *p = out->plan;
		CHECK(p->batch_count < REF_TOTAL);
		p->batches[p->batch_count++] = (work_batch){out->records, batch.count, key};
		out->records += batch.count;
	} else {
		Stream *s = out->stream;
		++s->batches;
		size_t left = batch.count, skip = batch.skip;
		for (size_t i = batch.first; i < batch.end; ++i) {
			const Run *r = run_at(out->input, i);
			size_t     n = r->units * r->width - skip;
			if (n > left)
				n = left;
			CHECK(s->count < REF_TOTAL);
			s->slices[s->count++] = (Slice){r, skip, n, s->batches};
			left -= n;
			skip = 0;
		}
		CHECK(!left);
	}
	return true;
}

#include "../../src/work/scheduling/prefix.h"

static bool indexed_records(const Comparison *c, const Operation ops[], Cost *cost, work_plan *out)
{
	const work_program *p       = &c->input.program;
	size_t              records = 0;
	for (size_t i = 0; i < p->operation_count; ++i)
		records += p->operations[i].record_count;
	size_t *end  = indices(records, cost);
	size_t  base = 0, spans = 0;
	for (size_t i = 0; i < p->operation_count; ++i) {
		const work_operation *op = p->operations + i;
		if (c->input.profile.carry)
			for (size_t r = 1; r < op->record_count; ++r) {
				++cost->gaps;
				if (op->records[r - 1].split_after)
					end[spans++] = base + r;
			}
		base += op->record_count;
		end[spans++] = base;
	}
	cost->writes = spans;

	out->batch_count        = 0;
	work_input       input  = {.order = end, .cost = cost, .program = p, .ops = ops};
	work_sink        sink   = {.input = &input, .plan = out};
	work_scan_result result = work_scan(&input, 0, spans, c->input.profile.capacity, &sink);
	if (!result.ok) {
		size_t i = result.position;
		CHECK(i < spans && i + 1 == cost->visits);
		CHECK(c->choice[WORK_ADJACENT].diagnostic.first == p->operations[input.op].id);
		CHECK(result.width == end[i] - (i ? end[i - 1] : 0));
		CHECK(c->choice[WORK_ADJACENT].diagnostic.second == result.width);
	}
	free(end);
	return result.ok;
}

static bool scan(const Run runs[], const size_t order[], size_t n, size_t capacity, Stream *out, Cost *cost)
{
	work_input input = {.runs = runs, .order = order, .cost = cost};
	work_sink  sink  = {.input = &input, .stream = out};
	return work_scan(&input, 0, n, capacity, &sink).ok;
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

		RefStep *step = &exec->step;
		int      id = r->op->name, v = id + 1;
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
	printf("%s: gap checks=%zu index writes=%zu bytes=%zu allocations=%zu visits=%zu slices=%zu\n",
	layout, cost.gaps, cost.writes, cost.bytes, cost.allocations, cost.visits, cost.slices);
}

/* The public plan has already passed the same checks as a scheduling
 * case. Compare the other three traversals while it is still live. */
static void layouts(const Comparison *c, const work_plan *plan, const Operation ops[], unsigned cuts)
{
	const RefAnswers *a       = &c->answers;
	int               n       = c->input.program.operation_count;
	RefProfile        profile = c->input.profile;
	bool              ok      = a->verdict == REF_OK;

	/* The indexed scan replaces only the batches in the executable
	 * plan. It must also decide feasibility when there is no plan. */
	work_batch batches[REF_TOTAL] = {0};

	work_plan indexed = *plan;
	indexed.batches   = batches;
	Cost records = {0}, direct = {0}, indirect = {0};
	CHECK(indexed_records(c, ops, &records, &indexed) == ok);

	Run    runs[REF_TOTAL], reversed[REF_TOTAL];
	size_t count = encode(ops, n, profile.carry, runs);
	for (size_t i = 0; i < count; ++i)
		reversed[count - 1 - i] = runs[i];
	Stream flat = {0}, via = {0};
	CHECK(scan(runs, NULL, count, profile.capacity, &flat, &direct) == ok);
	CHECK(indexed_runs(reversed, count, profile.capacity, &via, &indirect) == ok);
	CHECK(records.allocations == (n != 0) && indirect.allocations == (n != 0));
	CHECK(indirect.bytes == count * sizeof(size_t) && indirect.writes == count);
	CHECK(direct.visits == indirect.visits && direct.slices == indirect.slices);
	if (!ok) {
		CHECK(a->minimum == -1 && !a->partitions);
		return;
	}
	CHECK(records.visits == records.writes && records.slices == records.visits);
	CHECK(direct.visits == count && direct.slices == flat.count);
	verify(a, execute(&indexed), indexed.batch_count, cuts);
	for (size_t b = 0; b < indexed.batch_count; ++b)
		CHECK(indexed.batches[b].batch_class == plan->batches[b].batch_class);
	verify(a, decode(&flat), flat.batches, cuts);
	verify(a, decode(&via), via.batches, cuts);

	/* Same two ordered inputs as the renderer span fixture. Pin the
	 * public batches separately from replay and the minimum mask. */
	if (n != 2 || ops[0].gaps != 7 || ops[1].gaps != 7 || !profile.carry || ops[0].after || ops[0].batch_class != ops[1].batch_class)
		return;
	if (profile.capacity == 3) {
		const unsigned  joined[] = {3, 6, 8}, split[] = {3, 4, 7, 8};
		const unsigned *ends = ops[1].before ? split : joined;
		CHECK(plan->batch_count == (ops[1].before ? 4u : 3u));
		printf("fixed steps=21 break=%d ends=", ops[1].before);
		for (size_t i = 0; i < plan->batch_count; ++i) {
			work_batch batch = plan->batches[i];
			CHECK(batch.first == (i ? ends[i - 1] : 0));
			CHECK(batch.first + batch.count == ends[i] && !batch.batch_class);
			printf("%zu", batch.first + batch.count);
		}
		printf(" mask=%u\n", cuts);
		if (!ops[1].before) {
			/* 2+3+3 also minimizes the count, with different cuts. */
			CHECK(cuts == 36 && a->minimum == 3 && a->order->cuts[18] == REF_OK);
			CHECK(records.gaps == 6 && records.slices == 8 && direct.visits == 2 && direct.slices == 4);
			report("indexed records", records);
			report("direct runs", direct);
			report("indexed runs", indirect);
		}
	} else if (profile.capacity == 1 && !ops[1].before) {
		/* Repeat ordinal zero in place of one. The read, result,
		 * effects, exit and cut mask all stay the same. */
		flat.slices[1].offset = 0;
		Replay fault          = decode(&flat);
		CHECK(ref_check(a, &fault.trace, fault.cuts) == REF_WRONG_TRACE);
	}
}

static unsigned compare(Comparison *c, const Operation ops[], int n, RefProfile profile, unsigned number)
{
	Case t = explicit_case(ops, n, profile);
	begin_comparison(c, "fixed order grouping", number, &t);
	const RefAnswers *a = &c->answers;
	CHECK(a->logical == 1 && a->safe == 1);

	work_plan plan = check_policy(c, WORK_ADJACENT);
	unsigned  cuts = a->verdict == REF_OK ? c->choice[WORK_ADJACENT].partition.cuts : latest_cuts(a->order);
	CHECK((a->verdict == REF_OK) == (cuts != REF_MASKS));
	layouts(c, &plan, ops, cuts);
	work_plan_fini(&plan);
	return cuts;
}

/* Beyond the oracle. One run, wider than a size_t array could index
 * in bytes, must need only three output slices and a single visit. */
static void large_run(void)
{
	size_t    units = SIZE_MAX / 2, capacity = units;
	Operation op   = {1, 2 * units, 0, true, true, 0};
	Run       run  = {&op, 0, units, 2};
	Stream    flat = {0}, via = {0};
	Cost      direct = {0}, indirect = {0};
	CHECK(scan(&run, NULL, 1, capacity, &flat, &direct));
	CHECK(indexed_runs(&run, 1, capacity, &via, &indirect));
	CHECK(direct.visits == 1 && indirect.visits == 1 && direct.slices == 3 && indirect.slices == 3);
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
	printf("large run: records=%zu capacity=%zu visits=1 slices=3 run=%zu B range=%zu B\n",
	op.records, capacity, sizeof(work_run), sizeof(work_range));
}

void check_grouping(Comparison *c)
{
	/* A required chain fixes the order, including for the production
	 * policy. Reverse names exercise its existing order vector. */
	Operation ops[]  = {{2, 4, 0, true, false, 0}, {1, 4, 0, false, true, 0}};
	unsigned  passed = 0, total = 8 * 8 * 4 * 2 * 2 * 9;
	for (unsigned i = 0; i < total; ++i) {
		ops[0].gaps        = i & 7;
		ops[1].gaps        = (i >> 3) & 7;
		ops[0].after       = (i & 64) != 0;
		ops[1].before      = (i & 128) != 0;
		ops[1].batch_class = (i & 256) != 0;
		RefProfile profile = {.capacity = i / 1024, .carry = (i & 512) != 0, .binding_supported = true};
		passed += compare(c, ops, 2, profile, i) != REF_MASKS;
	}
	CHECK(passed == 5720 && total - passed == 3496);
	printf("fixed grouping: %u profiles, %u feasible, %u rejected, four traversals\n", total, passed, total - passed);

	/* The A vertices cannot form a block in this resolved DAG. Leave
	 * the intervening B in place even with room for all three. */
	Partition  chain = {{3, 2, {{0, 1}, {1, 2}}}, 2, {0, 1, 0}};
	BlockCheck block = check_blocks(&chain);
	CHECK(block.orders == 1 && !block.contiguous);
	Operation  aba[]   = {{1, 1, 0, false, false, 0}, {2, 1, 1, false, false, 0}, {3, 1, 0, false, false, 0}};
	RefProfile profile = {.capacity = 3, .binding_supported = true};
	CHECK(compare(c, aba, 3, profile, total) == 3);
	profile.capacity = 0;
	CHECK(compare(c, NULL, 0, profile, total + 1) == 0);

	/* The smallest irregular permission cannot be encoded by a
	 * single flag. All gaps change the cut. No gaps reject the step. */
	Operation three  = {1, 3, 0, false, false, 0};
	profile.capacity = 2;
	profile.carry    = true;
	three.gaps       = 1;
	CHECK(compare(c, &three, 1, profile, total + 2) == 1);
	three.gaps = 3;
	CHECK(compare(c, &three, 1, profile, total + 3) == 2);
	three.gaps = 0;
	CHECK(compare(c, &three, 1, profile, total + 4) == REF_MASKS);
	large_run();
}
