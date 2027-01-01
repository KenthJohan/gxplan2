#ifndef WORK_PREFIX_H
#define WORK_PREFIX_H

#include "runs.h"

/* A positive width identifies an infeasible unit. Source and sink
 * failures retain their own diagnostics. */
typedef struct {
	bool   ok;
	size_t position, width;
} work_scan_result;

/* Supply typed work_input, work_key and work_sink, and the functions
 * below. Each read yields one run at (position, offset). A source may
 * have side effects such as classifying an operation. Read exactly once
 * and keep the unconsumed suffix across cuts. Only emit whole batches.
 * Specialize the loop when the caller can prove a uniform layout. */
WORK_SCAN_INLINE work_scan_result work_scan(work_input *input, size_t first, size_t end, size_t capacity, work_sink *output)
{
	if (first == end)
		return (work_scan_result){.ok = true};
	work_key key;
	work_run run;
	if (!work_next(input, first, 0, &key, &run))
		return (work_scan_result){0};
	size_t i = first, skip = 0;
	while (i < end) {
		work_range batch = {.first = i, .skip = skip};
		work_key   head  = key;
		if (run.width > capacity)
			return (work_scan_result){.position = i, .width = run.width};
		for (;;) {
			size_t space = capacity - batch.count;
			batch.end    = i + 1;
			/* The first unit fits. Only repeated units can need
			 * a split. The first test eliminates the entire split
			 * path for a source of single indivisible spans. */
			if (run.records > run.width && run.records > space) {
				size_t count = run.width == 1 ? space : space - space % run.width;
				batch.count += count;
				run.records -= count;
				skip += count;
				break;
			}
			batch.count += run.records;
			if (run.more) {
				skip += run.records;
			} else {
				skip = 0;
				if (++i == end)
					break;
			}
			bool closed = run.after;
			if (!work_next(input, i, skip, &key, &run))
				return (work_scan_result){0};
			if (closed || run.before || run.width > capacity - batch.count || !work_equal(input, head, key))
				break;
		}
		if (!work_accept(output, head, batch))
			return (work_scan_result){0};
	}
	return (work_scan_result){.ok = true};
}

#endif
