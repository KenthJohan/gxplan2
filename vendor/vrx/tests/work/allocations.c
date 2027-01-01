/* Fail one positive request per compile, including growth with saved
 * alternatives. Use the same public declarations for every attempt. */
#include <vrx/vrx_work.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

extern void  *__real_calloc(size_t count, size_t width);
extern void  *__real_realloc(void *old, size_t bytes);
static size_t requests, reject;

void *__wrap_calloc(size_t count, size_t width)
{
	if (count && width && ++requests == reject)
		return NULL;
	return __real_calloc(count, width);
}

void *__wrap_realloc(void *old, size_t bytes)
{
	if (bytes && ++requests == reject)
		return NULL;
	return __real_realloc(old, bytes);
}

static work_location locate(const void *ctx, work_id v, size_t cell)
{
	(void)ctx;
	return (work_location){1 + (v - 1) / 2, cell};
}

static bool valid(const work_operation *op)
{
	return op->record_count == 1;
}

static work_support classify(const void *ctx, const work_operation *op)
{
	(void)ctx;
	(void)op;
	return (work_support){true, 1};
}

static void empty(const work_plan *p)
{
	assert(!p->steps && !p->outputs && !p->sources && !p->dependencies && !p->batches);
	assert(!p->step_count && !p->output_count && !p->source_count && !p->dependency_count && !p->batch_count);
}

int main(void)
{
	/* Each writer shares a location with its neighbour. All writers
	 * precede all readers by name. Ten independent conflicts grow
	 * both the arc array and the stack of untried directions. */
	enum { N = 20 };
	size_t         cell   = 0;
	work_region    region = {&cell, 1};
	work_version   versions[N];
	work_read      reads[N];
	work_write     writes[N];
	work_record    records[2 * N] = {0};
	work_operation ops[2 * N];
	for (size_t i = 0; i < N; ++i) {
		versions[i]    = (work_version){.id = i + 1, .extent = 1};
		reads[i]       = (work_read){i + 1, region};
		writes[i]      = (work_write){i + 1, region, region};
		records[N + i] = (work_record){.reads = reads + i, .read_count = 1};
		ops[i]         = (work_operation){.id = i + 1, .writes = writes + i, .write_count = 1, .records = records + i, .record_count = 1};
		ops[N + i]     = (work_operation){.id = N + i + 1, .events = &cell, .event_count = 1, .records = records + N + i, .record_count = 1};
	}
	work_binding binding = {.locate = locate};
	work_profile profile = {.capacity = 2, .classify = classify, .binding_supported = true};
	work_program program = {.versions = versions, .version_count = N, .operations = ops, .operation_count = 2 * N, .valid = valid};
	work_plan    saved, p;
	assert(work_compile(&program, binding, profile, &saved).status == WORK_OK);
	size_t total = requests;
	for (reject = 1; reject <= total; ++reject) {
		requests          = 0;
		work_diagnostic d = work_compile(&program, binding, profile, &p);
		assert(d.status == WORK_EXHAUSTED && !d.first && !d.second && !d.reasons && !strcmp(d.message, "storage or count exhausted"));
		empty(&p);
	}
	reject = 0;

	/* The last pair now needs both values at exit. No earlier
	 * direction can repair this collision. */
	work_output  outputs[] = {{1, reads[N - 2]}, {2, reads[N - 1]}};
	work_program terminal  = program;
	terminal.outputs       = outputs;
	terminal.output_count  = 2;
	work_diagnostic d      = work_compile(&terminal, binding, profile, &p);
	assert(d.status == WORK_UNSAFE && d.first == N - 1 && d.second == N && !d.reasons && !strcmp(d.message, "incompatible storage claims"));
	empty(&p);
	assert(work_compile(&program, binding, profile, &p).status == WORK_OK);
	assert(saved.step_count == 2 * N && p.step_count == 2 * N && p.dependency_count == N && saved.dependency_count == N);
	for (size_t i = 0; i < 2 * N; ++i)
		assert(p.steps[i].operation == saved.steps[i].operation);
	work_plan_fini(&p);
	work_plan_fini(&saved);
}
