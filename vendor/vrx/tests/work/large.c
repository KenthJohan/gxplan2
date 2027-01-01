#include "check.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void two_regions(bool read_cells)
{
	const size_t   keys[] = {0, SIZE_MAX, 0, 0, SIZE_MAX, 0, SIZE_MAX};
	work_version   entry  = {1, 7, 0, true, keys};
	size_t         cells[7];
	work_read      reads[7];
	work_record    records[7] = {0};
	work_operation ops[7];
	for (size_t i = 0; i < 7; ++i) {
		cells[i] = i;
		reads[i] = (work_read){entry.id, {cells + i, 1}};
		if (read_cells)
			records[i] = (work_record){.reads = reads + i, .read_count = 1};
		ops[i] = unit(i + 1, records + i, keys + i);
	}
	work_pair    edge    = {2, 6};
	work_program program = {.operations = ops, .operation_count = 7, .order = &edge, .order_count = 1, .valid = valid};
	work_profile profile = {2, false, true, event_class, keys};
	if (read_cells) {
		program.versions      = &entry;
		program.version_count = 1;
	}
	/* A B A | A | B A B favours two independent merges. Cull 4 and
	 * put the break on 5 instead. On A B A | B A B exchanging 5 and
	 * 6 beats the first piece's real saving. Never compose the two. */
	const char *orders[][WORK_POLICIES] = {
	{"123567", "123657", "132567", "123657"},
	{"1234567", "2134567", "1324657", "1324657"}};
	const char *lengths[][WORK_POLICIES] = {
	{"111111", "1122", "21111", "1122"},
	{"1111111", "121111", "21112", "21112"}};
	for (size_t fixed = 0; fixed <= 1; ++fixed) {
		ops[3].event_count  = fixed;
		ops[3].break_before = ops[3].break_after = fixed;
		ops[4].break_before                      = !fixed;
		for (work_policy p = WORK_STABLE; p < WORK_POLICIES; ++p) {
			work_policy_stats stats;
			work_plan         plan;
			work_binding      binding = {.locate = read_cells ? locate : NULL};
			CHECK(compile_comparison(&program, binding, profile, p, &stats, &plan).status == WORK_OK);
			CHECK(plan.step_count == strlen(orders[fixed][p]) && plan.batch_count == strlen(lengths[fixed][p]));
			CHECK(plan.source_count == (read_cells ? plan.step_count : 0));
			if (p == WORK_BY_CLASS || p == WORK_SELECT) {
				/* The crossing arc is inspected only if step 6 belongs
				 * to a piece still eligible for free permutation. */
				CHECK(stats.steps == plan.step_count && stats.arcs == fixed && stats.allocations == 1);
				CHECK(stats.regions == 1u + fixed && stats.saved == stats.regions);
				CHECK(stats.scratch_bytes == 2 * plan.step_count * sizeof(size_t));
				/* Both groups improve. Only the winning candidate is installed. */
				CHECK(stats.committed == (p == WORK_SELECT && !fixed ? 0 : plan.step_count));
				CHECK(stats.trials == (p == WORK_SELECT ? plan.step_count - 1 : 0));
			}
			size_t at = 0;
			for (size_t b = 0; b < plan.batch_count; ++b) {
				work_batch batch = plan.batches[b];
				CHECK(batch.first == at && batch.count == (size_t)(lengths[fixed][p][b] - '0'));
				for (size_t i = 0; i < batch.count; ++i, ++at) {
					size_t id = orders[fixed][p][at] - '1';
					CHECK(plan.steps[at].operation == ops + id && batch.batch_class == keys[id]);
					if (read_cells) {
						/* Last use distinguishes both winners from the last trial. */
						work_step step = plan.steps[at];
						CHECK(step.read_count == 1 && step.reads[0] < plan.source_count);
						work_source source = plan.sources[step.reads[0]];
						CHECK(source.cell == id && source.first == 0 && source.last == 2 * at + 1);
					}
				}
			}
			CHECK(at == plan.step_count);
			work_plan_fini(&plan);
		}
	}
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
	work_program program = {.operations = ops, .operation_count = n, .valid = valid};
	work_profile profile = {2, false, true, event_class, keys};
	size_t       batches[WORK_POLICIES], passes = 0;
	for (size_t width = 1; width < n; width *= 2)
		++passes;
	for (work_policy p = WORK_STABLE; p < WORK_POLICIES; ++p) {
		work_policy_stats stats;
		work_plan         plan;
		CHECK(compile_comparison(&program, (work_binding){0}, profile, p, &stats, &plan).status == WORK_OK);
		CHECK(plan.step_count == n && !plan.dependency_count && !plan.source_count);
		batches[p] = plan.batch_count;
		size_t pos = 0;
		for (size_t b = 0; b < plan.batch_count; ++b) {
			work_batch batch = plan.batches[b];
			CHECK(batch.first == pos && batch.count && batch.count <= 2 && batch.count <= n - pos);
			for (size_t j = 0; j < batch.count; ++j, ++pos) {
				size_t expected = pos;
				if (p == WORK_ADJACENT && pos < 2)
					expected = 1 - pos;
				if ((p == WORK_BY_CLASS || p == WORK_SELECT) && pos % 3)
					expected = pos % 3 == 1 ? pos + 1 : pos - 1;
				CHECK(expected < n && plan.steps[pos].operation == ops + expected);
				CHECK(batch.batch_class == keys[expected]);
			}
		}
		CHECK(pos == n);
		work_plan_fini(&plan);
		if (p == WORK_STABLE || p == WORK_ADJACENT) {
			CHECK(batches[p] == (p == WORK_STABLE ? n : n - 1));
			continue;
		}
		CHECK(batches[p] == n - n / 3 && !stats.trials);
		CHECK(stats.regions == 1 && stats.steps == n && !stats.arcs && !stats.destinations);
		CHECK(stats.order_checks == (p == WORK_SELECT ? 2u : 0u));
		CHECK(stats.scored == (p == WORK_SELECT ? n : 2 * n));
		CHECK(stats.copies == passes * n && stats.comparisons <= stats.copies);
		CHECK(stats.committed == n && stats.saved == n / 3 && stats.allocations == 1 && stats.scratch_bytes == 2 * n * sizeof(size_t));
		/* Count support, admission (including selection), class scores,
		 * lifetime refresh and emission. Count key tests and stores separately. */
		size_t visits = n + stats.steps + stats.scored + n + n;
		printf("%s scale n=%zu batches=%zu/%zu/%zu visits=%zu order_checks=%zu trials=%zu comparisons=%zu copies=%zu commit=%zu allocations=%zu scratch=%zu B\n",
		p == WORK_SELECT ? "select" : "class", n, batches[WORK_STABLE], batches[WORK_ADJACENT], batches[p],
		visits, stats.order_checks, stats.trials, stats.comparisons, stats.copies, stats.committed, stats.allocations, stats.scratch_bytes);
	}
	free(ops);
	free(keys);
}

/* Beyond the oracle. An explicit chain, declared backwards, spans two
 * surviving ends. The lower name must wait. Neither the cell span nor
 * the number of records fits a small bit mask. */
void check_large(void)
{
	two_regions(false);
	two_regions(true);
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
	work_plan_fini(&plan);
	for (size_t i = 0; i < N; ++i) {
		ops[i].event_count = 1;
		ops[i].events      = &data;
	}
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_OK);
	CHECK(plan.step_count == N && plan.dependency_count == N - 1 && plan.batch_count == 66);
	for (size_t i = 0; i < N; ++i)
		CHECK(plan.steps[i].operation->id == N - i);
	work_plan_fini(&plan);
	cells[0] = cells[1];
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_INVALID);
	cells[1] = 0;
	CHECK(work_compile(&program, binding, profile, &plan).status == WORK_INVALID);
}
