#include "check.h"
#include "../../src/work/internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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

static work_support event_class(const void *ctx, const work_operation *op)
{
	const size_t *keys = ctx;
	return (work_support){true, keys[op->id - 1]};
}

/* Independent, individually identifiable events. The classifier only
 * looks up a key. No interval or run information is passed to Work. */
static work_operation unit(size_t id, const work_record *record, const size_t *key)
{
	return (work_operation){.id = id, .function = key, .records = record, .record_count = 1, .events = key, .event_count = 1};
}

static void two_regions(void)
{
	const size_t   keys[] = {0, SIZE_MAX, 0, 0, SIZE_MAX, 0, SIZE_MAX};
	work_record    record = {0};
	work_operation ops[7];
	for (size_t i = 0; i < 7; ++i)
		ops[i] = unit(i + 1, &record, keys + i);
	ops[3].break_before = ops[3].break_after = true;
	work_pair        edge                    = {2, 6};
	work_program     program                 = {.operations = ops, .operation_count = 7, .order = &edge, .order_count = 1, .valid = valid};
	work_profile     profile                 = {2, false, true, event_class, keys};
	work_plan        plan;
	work_class_stats stats;
	CHECK(work_compile_policy(&program, (work_binding){0}, profile, WORK_BY_CLASS, &stats, &plan).status == WORK_OK);
	CHECK(stats.steps == 7 && stats.arcs == 1 && stats.regions == 2 && stats.committed == 6 && stats.saved == 2 && stats.allocations == 1);
	const size_t ids[] = {1, 3, 2, 4, 6, 5, 7}, lengths[] = {2, 1, 1, 1, 2};
	CHECK(plan.step_count == 7 && plan.batch_count == 5);
	for (size_t i = 0; i < 7; ++i)
		CHECK(plan.steps[i].operation == ops + ids[i] - 1);
	for (size_t i = 0; i < 5; ++i)
		CHECK(plan.batches[i].count == lengths[i]);
	work_free(&plan);
}

static void scaling(size_t n)
{
	size_t         *keys = malloc(n * sizeof(*keys));
	work_operation *ops  = malloc(n * sizeof(*ops));
	CHECK(keys && ops);
	work_record record = {0};
	for (size_t i = 0; i < n; ++i) {
		keys[i] = 2 * (i / 3) + (i % 3 == 1);
		ops[i]  = unit(i + 1, &record, keys + i);
	}
	work_program      program    = {.operations = ops, .operation_count = n, .valid = valid};
	work_profile      profile    = {2, false, true, event_class, keys};
	const work_policy policies[] = {WORK_STABLE, WORK_ADJACENT, WORK_BY_CLASS};
	size_t            batches[3];
	work_class_stats  stats;
	for (size_t p = 0; p < 3; ++p) {
		work_plan plan;
		CHECK(work_compile_policy(&program, (work_binding){0}, profile, policies[p], &stats, &plan).status == WORK_OK);
		CHECK(plan.step_count == n && !plan.dependency_count && !plan.source_count);
		batches[p] = plan.batch_count;
		size_t pos = 0;
		for (size_t b = 0; b < plan.batch_count; ++b) {
			work_batch batch = plan.batches[b];
			CHECK(batch.first == pos && batch.count && batch.count <= 2 && batch.count <= n - pos);
			for (size_t j = 0; j < batch.count; ++j, ++pos) {
				size_t expected = pos;
				if (policies[p] == WORK_ADJACENT && pos < 2)
					expected = 1 - pos;
				if (policies[p] == WORK_BY_CLASS && pos % 3)
					expected = pos % 3 == 1 ? pos + 1 : pos - 1;
				CHECK(expected < n && plan.steps[pos].operation == ops + expected);
				CHECK(batch.batch_class == keys[expected]);
			}
		}
		CHECK(pos == n);
		work_free(&plan);
	}
	free(ops);
	free(keys);
	CHECK(batches[0] == n && batches[1] == n - 1 && batches[2] == n - n / 3);
	size_t passes = 0;
	for (size_t width = 1; width < n; width *= 2)
		++passes;
	CHECK(stats.regions == 1 && stats.steps == n && !stats.arcs && !stats.destinations);
	CHECK(stats.scored == 2 * n && stats.copies == passes * n && stats.comparisons <= stats.copies);
	CHECK(stats.committed == n && stats.saved == n / 3 && stats.allocations == 1 && stats.scratch_bytes == 2 * n * sizeof(size_t));
	/* Initial support, region admission, both scores, refreshed lifetimes
	 * and final emission. Merge comparisons and rank stores are separate. */
	size_t visits = n + stats.steps + stats.scored + n + n;
	printf("class scale n=%zu batches=%zu/%zu/%zu regions=%zu visits=%zu comparisons=%zu copies=%zu commit=%zu allocations=%zu scratch=%zu B\n",
	n, batches[0], batches[1], batches[2], stats.regions, visits, stats.comparisons, stats.copies, stats.committed,
	stats.allocations, stats.scratch_bytes);
}

/* Beyond the oracle. An explicit chain, declared backwards, spans two
 * surviving ends. The lower name must wait. Neither the cell span nor
 * the number of records fits a small bit mask. */
void check_large(void)
{
	two_regions();
	const size_t sizes[] = {3, 6, 30, 300, 10000};
	for (size_t i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i)
		scaling(sizes[i]);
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
