#ifndef WORK_TESTS_FIXTURES_H
#define WORK_TESTS_FIXTURES_H

#include "reference.h"
#include <stddef.h>

/* Declarations only. The standalone interpreter and compiler executor
 * derive their observations separately. */
typedef struct Case {
	RefProgram program;
	RefBinding binding;
	RefProfile profile;
} Case;

static Case start(int versions, int operations)
{
	Case t              = {.profile = {.capacity = 2, .carry = true, .binding_supported = true}};
	t.program.nversions = versions;
	t.program.nops      = operations;
	for (int i = 0; i < versions; ++i)
		t.program.version[i] = (RefVersion){.name = i + 1, .extent = 1};
	for (int v = 1; v <= versions; ++v)
		for (int c = 0; c < REF_CELLS; ++c)
			t.binding.cell[v][c] = (RefLocation){v, c};
	for (int i = 0; i < operations; ++i)
		t.program.op[i].step = (RefStep){.name = i + 1, .nrecords = 1};
	return t;
}

static inline void literal(Case *t, int id, int v, unsigned region, unsigned value)
{
	RefOperation *op = t->program.op + id - 1;
	op->batch_class  = 'W';

	RefStep *s             = &op->step;
	s->write[s->nwrites++] = (RefWrite){v, region, region};
	s->parameter[0]        = value;
}

static inline void event(Case *t, int id, int kind)
{
	RefOperation *op         = t->program.op + id - 1;
	op->batch_class          = 'E';
	op->event[op->nevents++] = (RefEffect){kind, true};
}

static inline void read_one(Case *t, int id, int v, unsigned region)
{
	RefStep *s   = &t->program.op[id - 1].step;
	s->function  = REF_ADD;
	s->record[0] = (RefRecord){.nreads = 1, .read = {{v, region}}};
}

static inline void output(Case *t, int id, int v, unsigned region)
{
	t->program.output[t->program.noutputs++] = (RefOutput){id, {v, region}};
}

static inline void before(Case *t, int a, int b)
{
	t->program.pair[t->program.npairs++] = (RefPair){a, b};
}

static inline Case replacement_case(void)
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
	return t;
}

static inline Case effects_case(void)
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
	return t;
}

static inline Case possible_case(void)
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
	return t;
}

static inline Case repeated_case(unsigned constant)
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
		op->step.record[i] = (RefRecord){i, 41, i, constant, 1, {{1, i == 2 ? 2u : 1u}}};
	op->splits = 3;
	return t;
}

static inline Case regions_case(int result, bool payload)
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
	p->version[3].name                = result;
	t.binding.cell[result][0]         = (RefLocation){result, 0};
	literal(&t, 4, result, 1, 0);
	event(&t, 4, 'a');
	event(&t, 4, 'b');
	p->op[3].event[0].payload = payload;
	p->op[3].batch_class      = 'W';
	p->op[3].step.function    = REF_MAXIMUM;
	p->op[3].step.record[0]   = (RefRecord){.nreads = 3, .read = {{3, 7}, {3, 5}, {3, 5}}};
	output(&t, 19, result, 1);
	output(&t, 15, result, 1);
	t.binding.cell[2][3].allocation = t.binding.cell[3][3].allocation = 0;
	return t;
}

static inline Case writers_case(void)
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

static inline Case partial_replacement(int effect)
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
	event(&t, 4, effect);
	read_one(&t, 5, 2, 1);
	event(&t, 5, 'l');
	output(&t, 1, 2, 7);
	return t;
}

static inline int permutations(int n)
{
	int count = 1;
	for (int i = 2; i <= n; ++i)
		count *= i;
	return count;
}

/* The worker fixtures choose the last declaration first, keeping the
 * version rotation tied to that choice. Compiler rows choose the first
 * declaration first so that the identity permutation is first. */
static inline void permutation(int n, int code, int indices[], bool workers)
{
	for (int i = 0; i < n; ++i)
		indices[i] = i;
	for (int left = n, stride = permutations(n); left > 1; --left) {
		stride /= left;
		int i      = workers ? left - 1 : n - left;
		int j      = workers ? code % left : i + code / stride;
		code       = workers ? code / left : code % stride;
		int saved  = indices[i];
		indices[i] = indices[j];
		indices[j] = saved;
	}
}

static inline void reverse_lists(RefProgram *p, const RefProgram *src)
{
	for (int i = 0; i < p->noutputs; ++i)
		p->output[i] = src->output[p->noutputs - i - 1];
	for (int i = 0; i < p->npairs; ++i)
		p->pair[i] = src->pair[p->npairs - i - 1];
	for (int i = 0; i < p->nops; ++i) {
		RefStep *s = &p->op[i].step;
		for (int w = 0; w < s->nwrites / 2; ++w) {
			RefWrite tmp                 = s->write[w];
			s->write[w]                  = s->write[s->nwrites - 1 - w];
			s->write[s->nwrites - 1 - w] = tmp;
		}
	}
}

/* Stable IDs 1..5 can be printed directly or in a fixture's alphabet. */
static inline const RefOrder *find_order(const RefAnswers *a, const char *alphabet, const char *names)
{
	for (int i = 0; i < a->logical; ++i) {
		const RefTrace *t = &a->order[i].trace;
		int             j = 0;
		while (j < t->nsteps && alphabet[t->run[j].step.name - 1] == names[j])
			++j;
		if (j == t->nsteps && !names[j])
			return a->order + i;
	}
	return NULL;
}

#endif
