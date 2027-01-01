/* Time only the portable partition pass over a prepared, classified
 * order. A shared record array keeps gap discovery hot. */
#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { N      = 4096,
	CLASS     = 128,
	LIMIT     = 127,
	MAX_WIDTH = 17 };

static uint64_t now(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void measure(size_t width, partition_pass pass)
{
	static work_step      steps[N];
	static work_operation ops[N];
	static work_batch     batches[N];
	static size_t         order[N], classes[N];
	work_record           records[MAX_WIDTH] = {0};
	for (size_t r = 0; r < width; ++r)
		records[r] = (work_record){.ordinal = r, .split_after = r + 1 < width};
	for (size_t i = 0; i < N; ++i) {
		ops[i]             = (work_operation){.id = i + 1, .records = records, .record_count = width};
		steps[i].operation = ops + i;
		order[i]           = i;
		classes[i]         = i / CLASS;
	}
	work_profile profile = {.capacity = LIMIT, .carry_snapshot = true, .binding_supported = true};
	work_build   g       = {.graph = {.count = N, .live_count = N, .order = order}, .steps = steps, .classes = classes, .plan.batches = batches};
	size_t       length = CLASS * width, per_class = (length + LIMIT - 1) / LIMIT;
	size_t       count = 0, expected = N / CLASS * per_class;
	int          repeats = width == 1 ? 512 : 64;
	uint64_t     total   = 0;
	for (int run = -16; run < repeats; ++run) {
		memset(batches, 0, expected * sizeof(*batches));
		uint64_t start   = now();
		bool     ok      = work_partition(&g, profile, pass, 0, &count);
		uint64_t elapsed = now() - start;
		assert(ok && count == expected);
		if (run >= 0)
			total += elapsed;
		for (size_t i = 0; i < N; ++i)
			assert(order[i] == i && classes[i] == i / CLASS);
		for (size_t i = 0; i < count; ++i) {
			work_batch b = batches[i];
			if (pass == TRIAL) {
				assert(!b.first && !b.count && !b.batch_class);
			} else {
				size_t offset = i % per_class * LIMIT;
				assert(b.batch_class == i / per_class && b.first == b.batch_class * length + offset);
				assert(b.count == (i % per_class + 1 == per_class ? length - offset : LIMIT));
			}
		}
	}
	printf("work-%s-%zu,%zu,%d,%llu\n", pass == TRIAL ? "score" : "emit", width, count, repeats, (unsigned long long)total);
}

int main(void)
{
	measure(1, TRIAL);
	measure(1, EMIT);
	measure(MAX_WIDTH, TRIAL);
	measure(MAX_WIDTH, EMIT);
}
