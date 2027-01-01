#ifndef WORK_EXCHANGE_H
#define WORK_EXCHANGE_H

#include "order.h"
#include <stdbool.h>

/* Supply work_exchange_input and a scorer of a single adjacent reversal
 * in the original order. Only the domain sees entries and proof storage. */
typedef enum {
	WORK_SCORED,
	WORK_FORBIDDEN,
	WORK_SCORE_ERROR
} work_score;

static inline work_score work_exchange_score(const work_exchange_input *input, size_t right, size_t *count);

static bool work_choose_exchange(const work_exchange_input *input, size_t n, size_t original, work_choice *best)
{
	*best = (work_choice){.batches = original};
	for (size_t right = 1; right < n; ++right) {
		size_t     count;
		work_score score = work_exchange_score(input, right, &count);
		if (score == WORK_SCORE_ERROR)
			return false;
		/* Strict improvement keeps the original, then the leftmost tie. */
		if (score == WORK_SCORED && count < best->batches)
			*best = (work_choice){count, right};
	}
	return true;
}

#endif
