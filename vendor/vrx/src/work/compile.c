#include "internal.h"

void *work_grow(void *array, size_t *capacity, size_t width)
{
	if (*capacity > SIZE_MAX / width / 2)
		return NULL;
	size_t next   = *capacity ? *capacity * 2 : 8;
	void  *result = realloc(array, next * width);
	if (result)
		*capacity = next;
	return result;
}

static int compare_nodes(const void *x, const void *y)
{
	const work_node *a = x, *b = y;
	work_id          i = a->step.operation->id, j = b->step.operation->id;
	return (i > j) - (i < j);
}

static bool index_operations(work_build *g, const work_program *p)
{
	size_t n = p->operation_count;
	if (n > (SIZE_MAX - 1) / 2)
		return exhausted(g);
	g->nodes = calloc(n, sizeof(*g->nodes));
	g->queue = calloc(n, sizeof(*g->queue));
	g->order = calloc(n, sizeof(*g->order));
	if (n && (!g->nodes || !g->queue || !g->order))
		return exhausted(g);
	for (size_t i = 0; i < n; ++i)
		g->nodes[i] = (work_node){.step.operation = p->operations + i, .live = p->operations[i].event_count != 0};
	g->count = n;
	if (n)
		qsort(g->nodes, n, sizeof(*g->nodes), compare_nodes);
	for (size_t i = 0; i < n; ++i)
		if (!name(g, i) || (i && name(g, i) == name(g, i - 1)))
			return fail(g, WORK_INVALID, "operation name", name(g, i), 0);
	for (size_t i = 0; i < p->order_count; ++i) {
		work_pair pair = p->order[i];
		size_t    a = work_find(g, pair.before), b = work_find(g, pair.after);
		if (a == SIZE_MAX || b == SIZE_MAX)
			return fail(g, WORK_INVALID, "order endpoint", pair.before, pair.after);
		if (!work_link(g, a, b, WORK_ORDER))
			return false;
	}
	return true;
}

static const work_version *version(const work_program *p, work_id id)
{
	for (size_t i = 0; i < p->version_count; ++i)
		if (p->versions[i].id == id)
			return p->versions + i;
	return NULL;
}

static bool parents(work_build *g, const work_program *p)
{
	for (size_t i = 0; i < p->version_count; ++i) {
		const work_version *v = p->versions + i;
		if (!v->id || version(p, v->id) != v || (v->imported && v->parent))
			return fail(g, WORK_INVALID, "version name or import", v->id, v->parent);
		for (size_t depth = 1; v->parent; ++depth) {
			const work_version *parent = version(p, v->parent);
			if (!parent || parent->extent != v->extent)
				return fail(g, WORK_INVALID, "parent or extent", v->id, v->parent);
			if (depth >= p->version_count)
				return fail(g, WORK_INVALID, "parent cycle", v->id, v->parent);
			v = parent;
		}
	}
	return true;
}

static bool region(work_region r, size_t extent)
{
	if (r.count && !r.cells)
		return false;
	for (size_t i = 0; i < r.count; ++i)
		if (r.cells[i] >= extent || (i && r.cells[i] <= r.cells[i - 1]))
			return false;
	return true;
}

/* Index only declared writes and requested imports. Even a very sparse
 * selection in a large extent has no storage cost for the gaps. */
size_t work_lookup(const work_build *g, const work_version *v, size_t cell)
{
	for (size_t i = 0; i < g->definition_count; ++i)
		if (g->definitions[i].version == v && g->definitions[i].cell == cell)
			return i;
	return SIZE_MAX;
}

static bool define(work_build *g, const work_version *v, size_t cell, size_t writer, bool guaranteed)
{
	if (g->definition_count == g->definition_capacity) {
		work_definition *next = work_grow(g->definitions, &g->definition_capacity, sizeof(*next));
		if (!next)
			return exhausted(g);
		g->definitions = next;
	}
	g->definitions[g->definition_count++] = (work_definition){.version = v, .cell = cell, .writer = writer, .guaranteed = guaranteed};
	return true;
}

static bool writes(work_build *g, const work_program *p, bool *written)
{
	for (size_t i = 0; i < g->count; ++i) {
		work_step            *step = &g->nodes[i].step;
		const work_operation *op   = step->operation;
		if ((op->write_count && !op->writes) || !op->record_count || !op->records ||
		    (op->event_count && !op->events))
			return fail(g, WORK_INVALID, "operation arrays", op->id, 0);
		for (size_t w = 0; w < op->write_count; ++w) {
			work_write          write = op->writes[w];
			const work_version *v     = version(p, write.version);
			if (!v || v->imported || !region(write.possible, v->extent) || !region(write.guaranteed, v->extent))
				return fail(g, WORK_INVALID, "write target or region", op->id, write.version);
			written[v - p->versions] = true;
			size_t k                 = 0;
			for (size_t j = 0; j < write.possible.count; ++j) {
				size_t cell = write.possible.cells[j];
				if (work_lookup(g, v, cell) != SIZE_MAX)
					return fail(g, WORK_INVALID, "overlapping possible writes", op->id, v->id);
				bool guaranteed = k < write.guaranteed.count && write.guaranteed.cells[k] == cell;
				k += guaranteed;
				if (!define(g, v, cell, i, guaranteed))
					return false;
				++step->write_count;
			}
			if (k != write.guaranteed.count)
				return fail(g, WORK_INVALID, "guarantee outside possible write", op->id, v->id);
		}
		/* Direct definitions were appended in this operation's operand order. */
		step->writes = calloc(step->write_count, sizeof(*step->writes));
		if (step->write_count && !step->writes)
			return exhausted(g);
		for (size_t j = 0; j < step->write_count; ++j)
			step->writes[j] = g->definition_count - step->write_count + j;
	}
	for (size_t i = 0; i < p->version_count; ++i)
		if (!p->versions[i].imported && !written[i])
			return fail(g, WORK_INVALID, "version without writes", p->versions[i].id, 0);
	return true;
}

/* Only untouched cells inherit. A possible clobber ends the search
 * even if an ancestor would have supplied a defined value. */
static bool resolve(work_build *g, const work_program *p, work_read read, size_t reader, size_t *ids, size_t *used)
{
	const work_version *requested = version(p, read.version);
	work_id             owner     = reader == SIZE_MAX ? 0 : name(g, reader);
	if (!requested || !region(read.region, requested->extent))
		return fail(g, WORK_INVALID, "read version or region", owner, read.version);
	for (size_t j = 0; j < read.region.count; ++j) {
		size_t              cell = read.region.cells[j], id;
		const work_version *v    = requested;
		while ((id = work_lookup(g, v, cell)) == SIZE_MAX && v->parent)
			v = version(p, v->parent);
		if (id == SIZE_MAX && v->imported) {
			id = g->definition_count;
			if (!define(g, v, cell, SIZE_MAX, true))
				return false;
		}
		if (id == SIZE_MAX || !g->definitions[id].guaranteed)
			return fail(g, WORK_INVALID, "undefined read", owner, read.version);
		ids[(*used)++] = id;
		size_t writer  = g->definitions[id].writer;
		if (writer == SIZE_MAX)
			continue;
		if (reader == SIZE_MAX)
			g->nodes[writer].live = true;
		else if (!work_link(g, writer, reader, WORK_DATA))
			return false;
	}
	return true;
}

static bool inputs(work_build *g, const work_program *p)
{
	for (size_t i = 0; i < g->count; ++i) {
		work_step            *step = &g->nodes[i].step;
		const work_operation *op   = step->operation;
		for (size_t j = 0; j < op->record_count; ++j) {
			const work_record *r = op->records + j;
			if (r->ordinal != j || (r->read_count && !r->reads) || (r->split_after && j + 1 == op->record_count))
				return fail(g, WORK_INVALID, "record or split position", op->id, 0);
			for (size_t k = 0; k < r->read_count; ++k) {
				size_t n = r->reads[k].region.count;
				if (n > SIZE_MAX - step->read_count)
					return exhausted(g);
				step->read_count += n;
			}
		}
		step->reads = calloc(step->read_count, sizeof(*step->reads));
		if (step->read_count && !step->reads)
			return exhausted(g);
		size_t used = 0;
		for (size_t j = 0; j < op->record_count; ++j) {
			const work_record *r = op->records + j;
			for (size_t k = 0; k < r->read_count; ++k)
				if (!resolve(g, p, r->reads[k], i, step->reads, &used))
					return false;
		}
		if (!p->valid(op))
			return fail(g, WORK_INVALID, "domain function contract", op->id, 0);
	}
	work_plan *plan = &g->plan;
	plan->outputs   = calloc(p->output_count, sizeof(*plan->outputs));
	if (p->output_count && !plan->outputs)
		return exhausted(g);
	for (size_t i = 0; i < p->output_count; ++i) {
		const work_output *out = p->outputs + i;
		if (!out->id)
			return fail(g, WORK_INVALID, "output name", 0, 0);
		for (size_t j = 0; j < i; ++j)
			if (p->outputs[j].id == out->id)
				return fail(g, WORK_INVALID, "duplicate output", out->id, 0);
		size_t  n = out->read.region.count, used = 0;
		size_t *ids = calloc(n, sizeof(*ids));
		if (n && !ids)
			return exhausted(g);
		plan->outputs[plan->output_count++] = (work_exit){out, ids};
		if (!resolve(g, p, out->read, SIZE_MAX, ids, &used))
			return false;
	}
	return true;
}

bool work_prepare(work_build *g, const work_program *p, work_binding binding, work_profile profile)
{
	if ((p->version_count && !p->versions) || (p->operation_count && (!p->operations || !p->valid)) ||
	    (p->order_count && !p->order) || (p->output_count && !p->outputs))
		return fail(g, WORK_INVALID, "program arrays or domain validator", 0, 0);
	if (!index_operations(g, p) || !parents(g, p))
		return false;
	bool *written = calloc(p->version_count, sizeof(*written));
	if (p->version_count && !written)
		return exhausted(g);
	bool ok = writes(g, p, written);
	free(written);
	if (!ok || !inputs(g, p) || !work_project(g) || !work_store(g, binding))
		return false;

	if (!profile.binding_supported)
		return fail(g, WORK_UNSUPPORTED, "binding unsupported", 0, 0);
	if (g->live_count && !profile.classify)
		return fail(g, WORK_INVALID, "missing operation classifier", 0, 0);
	g->classes = g->queue;
	return work_partition(g, profile, INITIAL, 0, &g->initial_batches);
}

static bool publish(work_build *g, work_profile profile, work_choice choice)
{
	if (choice.right) {
		size_t *pair = g->order + choice.right - 1;
		size_t  left = pair[0];
		pair[0]      = pair[1];
		pair[1]      = left;
	}
	/* The last trial may have been forbidden, even on an unchanged order. */
	work_lifetimes(g, 0);
	work_plan *plan = &g->plan;
	plan->batches   = calloc(choice.batches, sizeof(*plan->batches));
	if (choice.batches && !plan->batches)
		return exhausted(g);
	if (!work_partition(g, profile, EMIT, 0, &plan->batch_count))
		return false;

	/* Transfer live operands only after every check has passed. */
	plan->steps = calloc(g->live_count, sizeof(*plan->steps));
	if (g->live_count && !plan->steps)
		return exhausted(g);
	for (size_t i = 0; i < g->live_count; ++i) {
		work_step *step                 = &g->nodes[g->order[i]].step;
		plan->steps[plan->step_count++] = *step;
		*step                           = (work_step){0};
	}
	return true;
}

static void free_step(work_step step)
{
	free(step.reads);
	free(step.writes);
}

void work_free(work_plan *p)
{
	for (size_t i = 0; i < p->step_count; ++i)
		free_step(p->steps[i]);
	for (size_t i = 0; i < p->output_count; ++i)
		free(p->outputs[i].reads);
	free(p->steps);
	free(p->outputs);
	free(p->dependencies);
	free(p->sources);
	free(p->batches);
	*p = (work_plan){0};
}

work_diagnostic work_finish(work_build *g, work_profile profile, const work_choice *choice, work_plan *plan)
{
	if (!choice || !publish(g, profile, *choice))
		work_free(&g->plan);
	for (size_t i = 0; i < g->count; ++i)
		free_step(g->nodes[i].step);
	free(g->nodes);
	free(g->arcs);
	free(g->order);
	free(g->queue);
	free(g->definitions);
	*plan = g->plan;
	return g->error;
}

work_diagnostic work_compile(const work_program *program, work_binding binding, work_profile profile, work_plan *plan)
{
	work_build  g = {0};
	work_choice choice;
	bool        ok = work_prepare(&g, program, binding, profile) && work_exchange(&g, profile, &choice);
	return work_finish(&g, profile, ok ? &choice : NULL, plan);
}
