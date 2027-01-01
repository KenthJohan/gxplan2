#ifndef WORK_EXCHANGE_H
#define WORK_EXCHANGE_H

#include <stdbool.h>
#include <stddef.h>

/* Define work_exchange_input, work_exchange_item and work_exchange_at
 * before including. A score request sees the current order. Zero names
 * the original, otherwise right is the second position of the swap.
 * The domain owns all legality checks and all derived scratch. */
typedef enum {
	WORK_SCORED,
	WORK_FORBIDDEN,
	WORK_SCORE_ERROR
} work_score;

static inline work_score work_exchange_score(work_exchange_input *input, size_t right, size_t *count);

static inline void work_exchange_pair(work_exchange_input *input, size_t right)
{
	work_exchange_item *a = work_exchange_at(input, right - 1);
	work_exchange_item *b = work_exchange_at(input, right);
	work_exchange_item  t = *a;
	*a                    = *b;
	*b                    = t;
}

static bool work_choose_exchange(work_exchange_input *input, size_t n, size_t *best)
{
	if (work_exchange_score(input, 0, best) != WORK_SCORED)
		return false;
	size_t winner = 0;
	for (size_t right = 1; right < n; ++right) {
		size_t count;
		work_exchange_pair(input, right);
		work_score score = work_exchange_score(input, right, &count);
		work_exchange_pair(input, right);
		if (score == WORK_SCORE_ERROR)
			return false;
		/* Strict improvement keeps the original, then the leftmost tie. */
		if (score == WORK_SCORED && count < *best) {
			*best  = count;
			winner = right;
		}
	}
	if (winner)
		work_exchange_pair(input, winner);
	return true;
}

#endif
