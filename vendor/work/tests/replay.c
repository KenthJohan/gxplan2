#include "check.h"

#include <string.h>

/* The executor has no expected program, order, immutable source map or
 * trace. Only its argument tells it which locations and records to use. */
typedef struct {
	work_location at;
	RefCell       value;
} Slot;

typedef struct {
	const work_plan *plan;
	Slot             slots[REF_VERSIONS * REF_CELLS];
	size_t           count;
	Replay           result;
} Machine;

static RefCell *address(Machine *m, work_location at)
{
	CHECK(at.allocation);
	for (size_t i = 0; i < m->count; ++i)
		if (m->slots[i].at.allocation == at.allocation && m->slots[i].at.offset == at.offset)
			return &m->slots[i].value;
	CHECK(m->count < REF_VERSIONS * REF_CELLS);
	Slot *slot = m->slots + m->count++;
	slot->at   = at;
	return &slot->value;
}

static unsigned mask(work_region region)
{
	unsigned bits = 0;
	for (size_t i = 0; i < region.count; ++i) {
		CHECK(region.cells[i] < REF_CELLS);
		bits |= 1u << region.cells[i];
	}
	return bits;
}

static RefSelection select_cells(Machine *m, work_read read, const size_t *ids, size_t count,
size_t *cursor, RefCell observed[])
{
	RefSelection selection = {(int)read.version, mask(read.region)};
	for (size_t i = 0; i < read.region.count; ++i) {
		CHECK(*cursor < count);
		size_t id = ids[(*cursor)++];
		CHECK(id < m->plan->source_count);
		work_source src                = m->plan->sources[id];
		RefCell     tag                = *address(m, src.location);
		observed[read.region.cells[i]] = tag;
		if (tag.version != (int)src.version->id || tag.index != (int)src.cell || tag.writer != (int)src.writer)
			m->result.stale = true;
	}
	return selection;
}

static void commit(Machine *m, work_step step, RefExecution *run, unsigned value)
{
	const work_operation *op = step.operation;
	RefStep              *s  = &run->step;
	if (s->function == REF_ADD)
		value += s->parameter[0];
	if (s->function == REF_LITERAL)
		value = s->parameter[0];
	CHECK(op->write_count <= REF_WRITES);
	size_t cursor = 0;
	for (size_t w = 0; w < op->write_count; ++w) {
		work_write write       = op->writes[w];
		s->write[s->nwrites++] = (RefWrite){(int)write.version, mask(write.possible), mask(write.guaranteed)};
		for (size_t i = 0; i < write.possible.count; ++i) {
			CHECK(cursor < step.write_count);
			size_t id = step.writes[cursor++], cell = write.possible.cells[i];
			CHECK(id < m->plan->source_count);
			work_source dst = m->plan->sources[id];
			CHECK(dst.version->id == write.version && dst.cell == cell && dst.writer == op->id);
			RefCell *tag = address(m, dst.location);
			*tag         = (RefCell){0};
			if (s->write[w].guaranteed & (1u << cell)) {
				unsigned result      = s->function == REF_LITERAL ? s->parameter[cell] : value;
				run->result[w][cell] = result;
				*tag                 = (RefCell){(int)write.version, (int)cell, s->name, result};
			}
		}
	}
	CHECK(cursor == step.write_count);
	const RefEffect *effects = op->events;
	RefTrace        *trace   = &m->result.trace;
	CHECK(op->event_count <= REF_EVENTS);
	for (size_t i = 0; i < op->event_count; ++i)
		trace->event[trace->nevents++] = (RefEvent){s->name, (int)i, effects[i], effects[i].payload ? value : 0};
}

Replay execute(const work_plan *p)
{
	Machine   m     = {.plan = p};
	RefTrace *trace = &m.result.trace;
	CHECK(p->step_count <= REF_OPS && p->output_count <= REF_OUTPUTS);
	for (size_t i = 0; i < p->source_count; ++i) {
		work_source s = p->sources[i];
		if (!s.writer) {
			const unsigned *entry = s.version->entry;
			CHECK(s.version->imported && s.cell < REF_CELLS);
			*address(&m, s.location) = (RefCell){(int)s.version->id, (int)s.cell, 0, entry[s.cell]};
		}
	}
	/* Advance by actual batch lengths. A partially accumulated step and
	 * its read cursor survive a cut. Only its final record commits. */
	size_t   flat = 0, ordinal = 0, cursor = 0;
	unsigned value = 0;
	for (size_t b = 0; b < p->batch_count; ++b) {
		work_batch batch = p->batches[b];
		CHECK(batch.first == flat && batch.count && batch.count <= REF_TOTAL - flat);
		if (b)
			m.result.cuts |= 1u << (flat - 1);
		for (size_t j = 0; j < batch.count; ++j, ++flat) {
			CHECK((size_t)trace->nsteps < p->step_count);
			work_step             step = p->steps[trace->nsteps];
			const work_operation *op   = step.operation;
			const Function       *fn   = op->function;
			RefExecution         *run  = trace->run + trace->nsteps;
			RefStep              *s    = &run->step;
			if (!ordinal) {
				s->name     = (int)op->id;
				s->function = fn->kind;
				memcpy(s->parameter, fn->parameter, sizeof(s->parameter));
			}
			CHECK(ordinal < op->record_count && ordinal < REF_RECORDS);
			const work_record *r       = op->records + ordinal;
			const Payload     *payload = r->payload;
			RefRecord         *record  = s->record + s->nrecords++;
			*record                    = (RefRecord){.ordinal = (int)r->ordinal, .label = payload->label, .local = payload->local, .constant = payload->constant};
			CHECK(r->read_count <= REF_READS);
			for (size_t k = 0; k < r->read_count; ++k) {
				RefCell  *observed             = run->read[ordinal][k];
				work_read read                 = r->reads[k];
				record->read[record->nreads++] = select_cells(&m, read, step.reads, step.read_count, &cursor, observed);
				for (size_t c = 0; c < read.region.count; ++c) {
					unsigned x = observed[read.region.cells[c]].value;
					if (x > value)
						value = x;
				}
			}
			if (++ordinal == op->record_count) {
				CHECK(cursor == step.read_count);
				commit(&m, step, run, value);
				++trace->nsteps;
				ordinal = cursor = value = 0;
			}
		}
	}
	CHECK(!ordinal && (size_t)trace->nsteps == p->step_count);
	for (size_t i = 0; i < p->output_count; ++i) {
		work_exit out          = p->outputs[i];
		RefExit  *actual       = trace->output + trace->noutputs++;
		actual->request.name   = (int)out.output->id;
		cursor                 = 0;
		actual->request.select = select_cells(&m, out.output->read, out.reads, out.output->read.region.count, &cursor, actual->cell);
	}
	return m.result;
}

/* Compare every interval, including unused cells, unread writes and
 * potential clobbers that do not appear in the final observations. */
bool matches_storage(const work_plan *p, const RefBinding *binding, const RefOrder *order)
{
	bool seen[REF_VERSIONS + 1][REF_CELLS] = {0};
	for (size_t i = 0; i < p->source_count; ++i) {
		work_source s = p->sources[i];
		size_t      v = s.version->id, c = s.cell;
		if (!v || v > REF_VERSIONS || c >= REF_CELLS || seen[v][c])
			return false;
		RefLocation loc  = binding->cell[v][c];
		RefLifetime life = order->life[v][c];
		if (!life.end || loc.allocation != s.location.allocation || loc.offset != s.location.offset ||
		    (size_t)life.begin != s.first || (size_t)life.end != s.last)
			return false;
		seen[v][c] = true;
	}
	for (int v = 1; v <= REF_VERSIONS; ++v)
		for (int c = 0; c < REF_CELLS; ++c)
			if (seen[v][c] != (order->life[v][c].end != 0))
				return false;
	return true;
}
