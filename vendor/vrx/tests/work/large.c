#include "check.h"

#include <stdint.h>

static bool valid(const work_operation *op)
{
	return op->function != NULL;
}

static work_location locate(const void *ctx, work_id version, size_t cell)
{
	(void)ctx;
	return (work_location){version, cell};
}

static work_support classify(const void *ctx, const work_operation *op)
{
	(void)ctx;
	(void)op;
	return (work_support){true, 0};
}

/* Beyond the oracle. An explicit chain, declared backwards, spans two
 * surviving ends. The lower name must wait. Neither the cell span nor
 * the number of records fits a small bit mask. */
void check_large(void)
{
	enum { N    = 257,
		RECORDS = 73 };
	work_operation ops[N];
	work_pair      pairs[N - 1];
	work_record    empty = {0}, records[RECORDS];
	const int      data  = 1;
	for (size_t i = 0; i < N; ++i) {
		ops[i] = (work_operation){.id = i + 1, .function = &data, .records = &empty, .record_count = 1};
		if (i)
			pairs[i - 1] = (work_pair){i + 1, i};
	}
	for (size_t i = 0; i < RECORDS; ++i)
		records[i] = (work_record){.ordinal = i, .split_after = i + 1 < RECORDS};
	size_t       cells[]            = {1, SIZE_MAX - 1};
	work_version v                  = {SIZE_MAX, SIZE_MAX, 0, true, &data};
	work_read    read               = {v.id, {cells, 2}};
	records[RECORDS - 1].reads      = &read;
	records[RECORDS - 1].read_count = 1;
	ops[0].records                  = records;
	ops[0].record_count             = RECORDS;
	ops[0].event_count = ops[N - 1].event_count = 1;
	ops[0].events = ops[N - 1].events = &data;
	work_program program              = {&v, 1, ops, N, NULL, 0, pairs, N - 1, valid};
	work_binding binding              = {locate, NULL};
	work_profile profile              = {5, true, true, classify, NULL};
	work_plan    plan;
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_OK);
	CHECK(plan.step_count == 2 && plan.steps[0].operation == ops + N - 1 && plan.steps[1].operation == ops);
	CHECK(plan.dependency_count == 1 && plan.dependencies[0].reasons == WORK_ORDER);
	CHECK(plan.batch_count == 15 && plan.batches[14].first == 70 && plan.batches[14].count == 4);
	CHECK(plan.source_count == 2 && plan.sources[1].cell == SIZE_MAX - 1 && plan.sources[1].last == 3);
	work_free(&plan);
	for (size_t i = 0; i < N; ++i) {
		ops[i].event_count = 1;
		ops[i].events      = &data;
	}
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_OK);
	CHECK(plan.step_count == N && plan.dependency_count == N - 1 && plan.batch_count == 66);
	for (size_t i = 0; i < N; ++i)
		CHECK(plan.steps[i].operation->id == N - i);
	work_free(&plan);
	cells[0] = cells[1];
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_INVALID);
	cells[1] = 0;
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_INVALID);
}
