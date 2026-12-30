#include "reference.h"

#include <stddef.h>

typedef bool Relation[REF_OPS + 1][REF_OPS + 1];

typedef struct {
	const RefVersion   *version[REF_VERSIONS + 1];
	const RefOperation *op[REF_OPS + 1];
	RefCell             source[REF_VERSIONS + 1][REF_CELLS];
	Relation            data, ordered;
	bool                live[REF_OPS + 1];
} Model;

static unsigned bits(int count)
{
	return (1u << count) - 1;
}

static bool bounded(const RefProgram *p)
{
	if (p->nversions > REF_VERSIONS || p->nops > REF_OPS ||
	    p->npairs > REF_OPS * REF_OPS || p->noutputs > REF_OUTPUTS)
		return false;
	for (int v = 0; v < p->nversions; ++v)
		if (p->version[v].name > REF_VERSIONS || p->version[v].extent > REF_CELLS)
			return false;
	int records = 0;
	for (int i = 0; i < p->nops; ++i) {
		const RefStep *s = &p->op[i].step;
		if (s->name > REF_OPS || s->nrecords > REF_RECORDS ||
		    s->nwrites > REF_WRITES || p->op[i].nevents > REF_EVENTS)
			return false;
		for (int r = 0; r < s->nrecords; ++r) {
			if (s->record[r].nreads > REF_READS)
				return false;
			++records;
		}
	}
	return records <= REF_TOTAL;
}

static bool has_version(const Model *m, int v)
{
	return v > 0 && v <= REF_VERSIONS && m->version[v];
}

static bool has_op(const Model *m, int id)
{
	return id > 0 && id <= REF_OPS && m->op[id];
}

/* First collect all direct definitions, including destructive writes with
 * no definition. Only an untouched cell can follow a parent link. */
static const char *definitions(const RefProgram *p, Model *m)
{
	unsigned covered[REF_VERSIONS + 1] = {0};
	bool     written[REF_VERSIONS + 1] = {0};
	for (int i = 0; i < p->nversions; ++i) {
		const RefVersion *v = &p->version[i];
		if (v->name <= 0 || m->version[v->name])
			return "version name";
		if (v->extent < 0 || (v->imported && v->parent))
			return "import or extent";
		m->version[v->name] = v;
		if (v->imported) {
			covered[v->name] = bits(v->extent);
			for (int c = 0; c < v->extent; ++c)
				m->source[v->name][c] = (RefCell){v->name, c, 0, v->entry[c]};
		}
	}
	for (int i = 0; i < p->nops; ++i) {
		const RefStep *s = &p->op[i].step;
		if (s->name <= 0 || m->op[s->name])
			return "operation name";
		m->op[s->name] = &p->op[i];
		if (s->nwrites < 0)
			return "write count";
		for (int w = 0; w < s->nwrites; ++w) {
			RefWrite write = s->write[w];
			int      v     = write.version;
			if (!has_version(m, v) || m->version[v]->imported)
				return "write target";
			if ((write.possible & ~bits(m->version[v]->extent)) ||
			    (write.guaranteed & ~write.possible))
				return "write region";
			if (covered[v] & write.possible)
				return "overlapping writes";
			covered[v] |= write.possible;
			written[v] = true;
			for (int c = 0; c < REF_CELLS; ++c)
				if (write.guaranteed & (1u << c))
					m->source[v][c] = (RefCell){v, c, s->name, 0};
		}
	}
	for (int i = 0; i < p->nversions; ++i) {
		const RefVersion *v = &p->version[i];
		if (!v->imported && !written[v->name])
			return "version without writes";
		int parent = v->parent;
		for (int depth = 1; parent; ++depth) {
			if (!has_version(m, parent) || m->version[parent]->extent != v->extent)
				return "invalid parent";
			if (depth >= p->nversions)
				return "parent cycle";
			parent = m->version[parent]->parent;
		}
		for (int c = 0; c < v->extent; ++c) {
			int from = v->name;
			while (from && !(covered[from] & (1u << c)))
				from = m->version[from]->parent;
			m->source[v->name][c] = m->source[from][c];
		}
	}
	return NULL;
}

/* Reader zero denotes an exit request. Count occurrences separately
 * even if they induce the same data pair. */
static int select_cells(Model *m, RefSelection sel, int reader)
{
	int v = sel.version;
	if (!has_version(m, v) || (sel.region & ~bits(m->version[v]->extent)))
		return -1;
	int count = 0;
	for (int c = 0; c < REF_CELLS; ++c) {
		if (!(sel.region & (1u << c)))
			continue;
		RefCell source = m->source[v][c];
		if (!source.version)
			return -1;
		++count;
		if (!source.writer)
			continue;
		if (reader)
			m->data[source.writer][reader] = true;
		else
			m->live[source.writer] = true;
	}
	return count;
}

static const char *inputs(const RefProgram *p, Model *m)
{
	for (int i = 0; i < p->nops; ++i) {
		const RefOperation *op = &p->op[i];
		const RefStep      *s  = &op->step;
		if (op->nevents < 0 || s->nrecords < 1 || (op->splits & ~bits(s->nrecords - 1)))
			return "events, records or split positions";
		int count = 0;
		for (int r = 0; r < s->nrecords; ++r) {
			const RefRecord *record = &s->record[r];
			if (record->ordinal != r || record->nreads < 0)
				return "record position or reads";
			for (int k = 0; k < record->nreads; ++k) {
				int n = select_cells(m, record->read[k], s->name);
				if (n < 0)
					return "invalid or undefined read";
				count += n;
			}
		}
		switch (s->function) {
		case REF_LITERAL:
			if (s->nrecords != 1 || s->record[0].nreads)
				return "literal inputs";
			break;
		case REF_ADD:
			if (count != 1)
				return "add inputs";
			break;
		case REF_MAXIMUM:
			if (!count)
				return "maximum inputs";
			break;
		default:
			return "unknown function";
		}
		if (op->nevents)
			m->live[s->name] = true;
	}
	for (int i = 0; i < p->noutputs; ++i) {
		const RefOutput *out = &p->output[i];
		if (out->name <= 0)
			return "output name";
		for (int j = 0; j < i; ++j)
			if (out->name == p->output[j].name)
				return "duplicate output";
		if (select_cells(m, out->select, 0) < 0)
			return "invalid or undefined output";
	}
	return NULL;
}

static void closure(Relation edges)
{
	for (int k = 1; k <= REF_OPS; ++k)
		for (int i = 1; i <= REF_OPS; ++i)
			for (int j = 1; j <= REF_OPS; ++j)
				if (edges[i][k] && edges[k][j])
					edges[i][j] = true;
}

static const char *validate(const RefProgram *p, Model *m)
{
	if (p->nversions < 0 || p->nops < 0 || p->noutputs < 0 || p->npairs < 0)
		return "negative declaration count";
	const char *error = definitions(p, m);
	if (error)
		return error;
	error = inputs(p, m);
	if (error)
		return error;
	for (int i = 0; i < p->npairs; ++i) {
		RefPair pair = p->pair[i];
		if (!has_op(m, pair.first) || !has_op(m, pair.second))
			return "order reference";
		m->ordered[pair.first][pair.second] = true;
	}

	/* The full union is only for cycle rejection. Only explicit order
	 * survives a path through omitted work. */
	Relation all;
	for (int i = 1; i <= REF_OPS; ++i)
		for (int j = 1; j <= REF_OPS; ++j)
			all[i][j] = m->data[i][j] || m->ordered[i][j];
	closure(all);
	for (int i = 1; i <= REF_OPS; ++i)
		if (all[i][i])
			return "data or order cycle";
	closure(m->ordered);
	for (int pass = 0; pass < p->nops; ++pass)
		for (int i = 1; i <= REF_OPS; ++i)
			for (int j = 1; j <= REF_OPS; ++j)
				if (m->live[j] && m->data[i][j])
					m->live[i] = true;
	return NULL;
}

typedef unsigned Values[REF_VERSIONS + 1][REF_CELLS];

static RefCell observe(const Model *m, Values values, RefOrder *order, int version, int index, int instant)
{
	RefCell cell = m->source[version][index];
	if (cell.writer)
		cell.value = values[cell.version][index];
	order->life[cell.version][index].end = instant;
	return cell;
}

/* Source cells never change. Read all records before producing any result. */
static void interpret(const RefProgram *p, const Model *m, const int ids[], int n, RefOrder *order)
{
	Values    values = {0};
	RefTrace *t      = &order->trace;
	t->nsteps        = n;
	for (int i = 0; i < n; ++i) {
		const RefOperation *op  = m->op[ids[i]];
		const RefStep      *s   = &op->step;
		RefExecution       *run = &t->run[i];
		run->step               = *s;
		int      write_at       = 2 * (i + 1);
		unsigned maximum        = 0;
		for (int r = 0; r < s->nrecords; ++r) {
			for (int k = 0; k < s->record[r].nreads; ++k) {
				RefSelection sel = s->record[r].read[k];
				for (int c = 0; c < REF_CELLS; ++c) {
					if (!(sel.region & (1u << c)))
						continue;
					RefCell cell       = observe(m, values, order, sel.version, c, write_at - 1);
					run->read[r][k][c] = cell;
					if (cell.value > maximum)
						maximum = cell.value;
				}
			}
		}

		unsigned scalar = maximum;
		if (s->function == REF_ADD)
			scalar += s->parameter[0];
		if (s->function == REF_LITERAL)
			scalar = s->parameter[0];
		for (int w = 0; w < s->nwrites; ++w) {
			RefWrite write = s->write[w];
			for (int c = 0; c < REF_CELLS; ++c) {
				if (!(write.possible & (1u << c)))
					continue;
				order->life[write.version][c] = (RefLifetime){write_at, write_at};
				if (write.guaranteed & (1u << c)) {
					unsigned result          = s->function == REF_LITERAL ? s->parameter[c] : scalar;
					values[write.version][c] = result;
					run->result[w][c]        = result;
				}
			}
		}
		for (int e = 0; e < op->nevents; ++e) {
			RefEffect effect       = op->event[e];
			t->event[t->nevents++] = (RefEvent){s->name, e, effect, effect.payload ? scalar : 0};
		}
	}
	t->noutputs = p->noutputs;
	for (int i = 0; i < p->noutputs; ++i) {
		RefSelection sel     = p->output[i].select;
		t->output[i].request = p->output[i];
		for (int c = 0; c < REF_CELLS; ++c)
			if (sel.region & (1u << c))
				t->output[i].cell[c] = observe(m, values, order, sel.version, c, 2 * n + 1);
	}
}

static bool same_cell(RefCell a, RefCell b)
{
	return a.version == b.version && a.index == b.index && a.writer == b.writer && a.value == b.value;
}

/* Replay the trace on actual locations. Each source can be installed
 * at most once, so this also bounds the number of distinct locations. */
typedef struct {
	RefLocation location;
	RefCell     tag;
	int         installed;
} Slot;

typedef struct {
	int  count;
	Slot slot[REF_VERSIONS * REF_CELLS];
} Store;

static Slot *find_slot(Store *store, RefLocation loc)
{
	for (int i = 0; i < store->count; ++i) {
		RefLocation at = store->slot[i].location;
		if (loc.allocation == at.allocation && loc.offset == at.offset)
			return &store->slot[i];
	}
	return NULL;
}

static bool install(Store *store, RefLocation loc, RefCell cell, int instant)
{
	if (!loc.allocation)
		return false;
	Slot *slot = find_slot(store, loc);
	if (slot && slot->installed == instant)
		return false;
	if (!slot)
		slot = &store->slot[store->count++];
	*slot = (Slot){loc, cell, instant};
	return true;
}

static bool matches(Store *store, const RefBinding *binding, RefCell cell)
{
	Slot *slot = find_slot(store, binding->cell[cell.version][cell.index]);
	return slot && same_cell(slot->tag, cell);
}

static bool replay(const Model *m, const RefBinding *binding, const RefOrder *order)
{
	const RefTrace *t     = &order->trace;
	Store           store = {0};
	for (int v = 1; v <= REF_VERSIONS; ++v) {
		if (!m->version[v] || !m->version[v]->imported)
			continue;
		for (int c = 0; c < m->version[v]->extent; ++c)
			if (order->life[v][c].end && !install(&store, binding->cell[v][c], m->source[v][c], 0))
				return false;
	}
	for (int i = 0; i < t->nsteps; ++i) {
		const RefExecution *run = &t->run[i];
		const RefStep      *s   = &run->step;
		for (int r = 0; r < s->nrecords; ++r)
			for (int k = 0; k < s->record[r].nreads; ++k)
				for (int c = 0; c < REF_CELLS; ++c)
					if ((s->record[r].read[k].region & (1u << c)) &&
					    !matches(&store, binding, run->read[r][k][c]))
						return false;

		for (int w = 0; w < s->nwrites; ++w) {
			RefWrite write = s->write[w];
			for (int c = 0; c < REF_CELLS; ++c) {
				if (!(write.possible & (1u << c)))
					continue;
				RefCell cell = {0}; /* A potential clobber destroys the tag. */
				if (write.guaranteed & (1u << c))
					cell = (RefCell){write.version, c, s->name, run->result[w][c]};
				if (!install(&store, binding->cell[write.version][c], cell, i + 1))
					return false;
			}
		}
	}
	for (int i = 0; i < t->noutputs; ++i)
		for (int c = 0; c < REF_CELLS; ++c)
			if ((t->output[i].request.select.region & (1u << c)) &&
			    !matches(&store, binding, t->output[i].cell[c]))
				return false;
	return true;
}

/* Flatten exactly once per order. A gap lies either inside a step or
 * between two surviving steps. Neither class nor capacity grants a cut. */
static void partitions(const Model *m, const RefProfile *profile, RefOrder *order)
{
	const RefOperation *record[REF_TOTAL];
	unsigned            allowed = 0, required = 0, internal = 0;
	int                 count       = 0;
	unsigned            unavailable = profile->binding_supported ? 0 : REF_NO_BINDING;
	for (int i = 0; i < order->trace.nsteps; ++i) {
		int                 id = order->trace.run[i].step.name;
		const RefOperation *op = m->op[id];
		if (profile->unsupported[id])
			unavailable |= REF_NO_OPERATION;
		if (count) {
			unsigned gap = 1u << (count - 1);
			allowed |= gap;
			if (op->before || record[count - 1]->after)
				required |= gap;
		}
		allowed |= op->splits << count;
		internal |= bits(op->step.nrecords - 1) << count;
		for (int r = 0; r < op->step.nrecords; ++r)
			record[count++] = op;
	}

	order->minimum = -1;
	unsigned masks = count ? 1u << (count - 1) : 1;
	for (unsigned cuts = 0; cuts < masks; ++cuts) {
		if ((cuts & ~allowed) || (required & ~cuts))
			continue;
		if (!order->safe) {
			order->cuts[cuts] = REF_UNSAFE;
			continue;
		}
		unsigned blocked = unavailable;
		if (!profile->carry && (cuts & internal))
			blocked |= REF_NO_SNAPSHOT;
		int      batches = 0;
		unsigned size    = 0;
		for (int r = 0; r < count; ++r) {
			if (!r || (cuts & (1u << (r - 1)))) {
				++batches;
				size = 0;
			} else if (record[r]->batch_class != record[r - 1]->batch_class) {
				blocked |= REF_MIXED_CLASSES;
			}
			if (++size > profile->capacity)
				blocked |= REF_OVER_CAPACITY;
		}
		order->blocked[cuts] = blocked;
		order->cuts[cuts]    = blocked ? REF_UNSUPPORTED : REF_OK;
		if (blocked)
			continue;
		++order->partitions;
		if (order->minimum < 0 || batches < order->minimum)
			order->minimum = batches;
	}
}

typedef struct {
	const RefProgram *program;
	const RefBinding *binding;
	const RefProfile *profile;
	RefAnswers       *answers;
	Model             model;
	int               ids[REF_OPS], count;
} Search;

static void permute(Search *search, int depth)
{
	int *ids = search->ids;
	int  n   = search->count;
	if (depth < n) {
		for (int i = depth; i < n; ++i) {
			int saved  = ids[depth];
			ids[depth] = ids[i];
			ids[i]     = saved;
			permute(search, depth + 1);
			ids[i]     = ids[depth];
			ids[depth] = saved;
		}
		return;
	}

	const Model *m = &search->model;
	for (int i = 0; i < n; ++i)
		for (int j = 0; j < i; ++j)
			if (m->data[ids[i]][ids[j]] || m->ordered[ids[i]][ids[j]])
				return;

	RefAnswers *a     = search->answers;
	RefOrder   *order = &a->order[a->logical++];
	*order            = (RefOrder){0};
	interpret(search->program, m, ids, n, order);
	order->safe = replay(m, search->binding, order);
	partitions(m, search->profile, order);
	if (order->safe)
		++a->safe;
	a->partitions += order->partitions;
	if (order->minimum >= 0 && (a->minimum < 0 || order->minimum < a->minimum))
		a->minimum = order->minimum;
}

void ref_enumerate(const RefProgram *p, const RefBinding *binding, const RefProfile *profile, RefAnswers *a)
{
	a->logical = a->safe = a->partitions = 0;
	a->minimum                           = -1;
	if (!bounded(p)) {
		a->error   = "reference bounds exceeded";
		a->verdict = REF_LIMIT;
		return;
	}
	Search search = {.program = p, .binding = binding, .profile = profile, .answers = a};
	a->error      = validate(p, &search.model);
	if (a->error) {
		a->verdict = REF_INVALID;
		return;
	}
	for (int i = 1; i <= REF_OPS; ++i)
		if (search.model.live[i])
			search.ids[search.count++] = i;
	permute(&search, 0);
	if (!a->safe)
		a->verdict = REF_UNSAFE;
	else if (!a->partitions)
		a->verdict = REF_UNSUPPORTED;
	else
		a->verdict = REF_OK;
}

/* Walk expected lengths only, after matching the candidate's counts.
 * Padding, unused array slots and the order of named outputs are immaterial. */
static bool same_selection(RefSelection a, RefSelection b, const RefCell x[], const RefCell y[])
{
	if (a.version != b.version || a.region != b.region)
		return false;
	for (int c = 0; c < REF_CELLS; ++c)
		if ((a.region & (1u << c)) && !same_cell(x[c], y[c]))
			return false;
	return true;
}

static bool same_writes(const RefExecution *expected, const RefExecution *actual)
{
	bool used[REF_WRITES] = {0};
	int  n                = expected->step.nwrites;
	for (int i = 0; i < n; ++i) {
		RefWrite x = expected->step.write[i];
		int      j;
		for (j = 0; j < n; ++j) {
			RefWrite y = actual->step.write[j];
			if (!used[j] && x.version == y.version && x.possible == y.possible &&
			    x.guaranteed == y.guaranteed)
				break;
		}
		if (j == n)
			return false;
		used[j] = true;
		for (int c = 0; c < REF_CELLS; ++c)
			if ((x.guaranteed & (1u << c)) && expected->result[i][c] != actual->result[j][c])
				return false;
	}
	return true;
}

static bool same_execution(const RefExecution *expected, const RefExecution *actual)
{
	const RefStep *a = &expected->step, *b = &actual->step;
	if (a->name != b->name || a->function != b->function ||
	    a->nrecords != b->nrecords || a->nwrites != b->nwrites)
		return false;
	for (int c = 0; c < REF_CELLS; ++c)
		if (a->parameter[c] != b->parameter[c])
			return false;
	if (!same_writes(expected, actual))
		return false;
	for (int r = 0; r < a->nrecords; ++r) {
		const RefRecord *x = &a->record[r], *y = &b->record[r];
		if (x->ordinal != y->ordinal || x->label != y->label || x->local != y->local ||
		    x->constant != y->constant || x->nreads != y->nreads)
			return false;
		for (int k = 0; k < x->nreads; ++k)
			if (!same_selection(x->read[k], y->read[k], expected->read[r][k], actual->read[r][k]))
				return false;
	}
	return true;
}

static bool same_trace(const RefTrace *a, const RefTrace *b)
{
	if (a->nsteps != b->nsteps || a->nevents != b->nevents || a->noutputs != b->noutputs)
		return false;
	for (int i = 0; i < a->nsteps; ++i)
		if (!same_execution(&a->run[i], &b->run[i]))
			return false;
	for (int i = 0; i < a->nevents; ++i) {
		RefEvent x = a->event[i], y = b->event[i];
		if (x.op != y.op || x.ordinal != y.ordinal || x.effect.kind != y.effect.kind ||
		    x.effect.payload != y.effect.payload || (x.effect.payload && x.value != y.value))
			return false;
	}
	for (int i = 0; i < a->noutputs; ++i) {
		const RefExit *x = &a->output[i];
		int            j = 0;
		while (j < b->noutputs && b->output[j].request.name != x->request.name)
			++j;
		if (j == b->noutputs)
			return false;
		const RefExit *y = &b->output[j];
		if (!same_selection(x->request.select, y->request.select, x->cell, y->cell))
			return false;
	}
	return true;
}

RefVerdict ref_check(const RefAnswers *a, const RefTrace *actual, unsigned cuts)
{
	if (a->verdict == REF_INVALID || a->verdict == REF_LIMIT)
		return a->verdict;
	for (int i = 0; i < a->logical; ++i) {
		const RefOrder *order = &a->order[i];
		if (!same_trace(&order->trace, actual))
			continue;
		if (cuts >= REF_MASKS)
			return REF_BAD_CUT;
		if (order->cuts[cuts] != REF_OK)
			return order->cuts[cuts];
		int batches = actual->nsteps ? 1 : 0;
		for (; cuts; cuts >>= 1)
			batches += cuts & 1u;
		return batches == a->minimum ? REF_OK : REF_NONMINIMAL;
	}
	return REF_WRONG_TRACE;
}
