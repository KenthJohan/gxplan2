#ifndef WORK_RUNS_H
#define WORK_RUNS_H

#include <stdbool.h>
#include <stddef.h>

/* Keep the typed loop and its hot accessors together where supported.
 * Inlining affects cost only. The interface itself requires C11. */
#if defined(__GNUC__)
#define WORK_SCAN_INLINE static inline __attribute__((always_inline))
#else
#define WORK_SCAN_INLINE static inline
#endif

/* Positive record count, a multiple of the positive indivisible width.
 * Every intermediate unit boundary admits a cut.
 * A break applies only at the indicated outer edge. An input with
 * irregular gaps supplies successive runs at the same position. */
typedef struct {
	size_t records, width;
	bool   before, after, more;
} work_run;

/* [first,end) in the source order, skip records in the first item.
 * Count includes any partial last item. */
typedef struct {
	size_t first, end, skip, count;
} work_range;

#endif
