#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* One build at a time on the benchmark coordinator. Only temporary
 * allocations may use the workspace. Owned outputs always use libc. */
enum stage { EXPAND,
	DEPEND,
	CULL,
	SCHEDULE,
	PUBLISH,
	CLEANUP,
	STAGES };
enum slot {
	PASSES,
	PHASES,
	PREFIXES,
	NODES,
	ORDER,
	QUEUE,
	CONFLICTS,
	RESULTS,
	USES,
	ARCS,
	LOOKUP,
	ROWS,
	TEMP_COUNT,
	DECL = TEMP_COUNT,
	ACCESSES,
	OUTPUT,
	DEPS,
	SLOTS
};

void reset_workspace(void);

#ifdef PROFILE
void mark_stage(enum stage next);
#else
#define mark_stage(next) ((void)0)
#endif

#ifdef AUDIT
struct analysis;
void  count_arcs(const struct analysis *g);
void  occupied(enum slot key, size_t bytes);
void  lookup_probe(void);
void *own(enum slot key, void *p, size_t bytes);
#define OWN(key, bytes)         own(key, malloc(bytes), bytes)
#define ZERO(key, count, width) own(key, calloc(count, width), (count) * (width))
#else
#define count_arcs(g)           ((void)0)
#define occupied(key, bytes)    ((void)0)
#define lookup_probe()          ((void)0)
#define OWN(key, bytes)         malloc(bytes)
#define ZERO(key, count, width) calloc(count, width)
#endif

#if defined(AUDIT) || defined(ARRAYS) || defined(ARENA)
void *temp(enum slot key, void *old, size_t count, size_t width, int clear);
void  drop(enum slot key, void *p);
#define CLEAR(key, count, width) temp(key, NULL, count, width, 1)
#define GROW(key, p, bytes)      temp(key, p, 1, bytes, 0)
#else
#define CLEAR(key, count, width) calloc(count, width)
#define GROW(key, p, bytes)      realloc(p, bytes)
#define drop(key, p)             free(p)
#endif

#ifdef AUDIT
void audit_begin(void);
void audit_end(void);
void audit_header(void);
void fail_request(unsigned ordinal);
#endif
