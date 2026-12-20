#include "probe.h"
#include "graph/internal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The comparison has one persistent caller, with non-overlapping builds.
 * Outputs and borrowed groups never come from these temporary slots. */
#if defined(ARRAYS) || defined(ARENA)
static _Thread_local size_t retained;
#endif
#ifdef ARRAYS
static _Thread_local struct {
	void  *data;
	size_t capacity;
} buffers[TEMP_COUNT];
#endif
#ifdef ARENA
typedef struct page {
	struct page *next;
	size_t       size, cursor;
	max_align_t  data[];
} page_t;

static _Thread_local page_t *pages, *current;
static _Thread_local size_t  active, previous[TEMP_COUNT];
#endif

#ifdef AUDIT
typedef struct {
	size_t used, reserved;
} space_t;
enum { DECLARATIONS,
	INDEX,
	EDGES,
	OTHER,
	PUBLISHED,
	TOTAL,
	CATEGORIES };
static const unsigned category[SLOTS] = {
[PASSES]    = OTHER,
[PHASES]    = OTHER,
[PREFIXES]  = OTHER,
[NODES]     = OTHER,
[ORDER]     = OTHER,
[QUEUE]     = OTHER,
[CONFLICTS] = OTHER,
[RESULTS]   = INDEX,
[USES]      = INDEX,
[ARCS]      = EDGES,
[LOOKUP]    = EDGES,
[ROWS]      = EDGES,
[DECL]      = DECLARATIONS,
[ACCESSES]  = DECLARATIONS,
[OUTPUT]    = PUBLISHED,
[DEPS]      = PUBLISHED};
static struct {
	space_t  slots[SLOTS], peak[CATEGORIES];
	size_t   calls, frees, probes, edges, unique, arcs, lookup, published;
	unsigned requests, fail;
} trace;

static size_t maximum(size_t a, size_t b)
{
	return a > b ? a : b;
}

static void sample(void)
{
	space_t now[CATEGORIES] = {0};
	for (unsigned i = 0; i < SLOTS; ++i) {
		space_t *s = &now[category[i]];
		assert(trace.slots[i].used <= trace.slots[i].reserved);
		s->used += trace.slots[i].used;
		s->reserved += trace.slots[i].reserved;
	}
#ifdef ARENA
	/* Charge active slices to their owners. Unassigned page bytes,
	 * padding and abandoned growth slices remain reserved as scratch. */
	size_t assigned = now[INDEX].reserved + now[EDGES].reserved + now[OTHER].reserved;
	assert(assigned <= retained);
	now[OTHER].reserved += retained - assigned;
#endif
	for (unsigned i = 0; i < TOTAL; ++i) {
		now[TOTAL].used += now[i].used;
		now[TOTAL].reserved += now[i].reserved;
	}
	for (unsigned i = 0; i < CATEGORIES; ++i) {
		trace.peak[i].used     = maximum(trace.peak[i].used, now[i].used);
		trace.peak[i].reserved = maximum(trace.peak[i].reserved, now[i].reserved);
	}
	trace.arcs      = maximum(trace.arcs, trace.slots[ARCS].reserved);
	trace.lookup    = maximum(trace.lookup, trace.slots[LOOKUP].reserved);
	trace.published = maximum(trace.published, trace.slots[DEPS].reserved);
}

void audit_begin(void)
{
	memset(&trace, 0, sizeof(trace));
#ifdef ARRAYS
	for (unsigned i = 0; i < TEMP_COUNT; ++i)
		trace.slots[i].reserved = buffers[i].capacity;
#endif
	sample();
}

void fail_request(unsigned ordinal)
{
	trace.fail = ordinal;
}

void occupied(enum slot key, size_t bytes)
{
	space_t *s = &trace.slots[key];
	if (key == ACCESSES)
		s->used += bytes;
	else if (key == QUEUE)
		s->used = maximum(s->used, bytes);
	else
		s->used = bytes;
	sample();
}

void *own(enum slot key, void *p, size_t bytes)
{
	assert(p || !bytes);
	trace.calls++;
	trace.slots[key].reserved += bytes;
	if (key != ACCESSES)
		trace.slots[key].used += bytes;
	sample();
	return p;
}

void lookup_probe(void)
{
	++trace.probes;
}

static int compare_keys(const void *x, const void *y)
{
	uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y;
	return (a > b) - (a < b);
}

/* Independent count includes culled pairs. Probe memory is outside VRX. */
void count_arcs(const vrx_analysis_t *g)
{
	uint64_t *keys = malloc(g->count * sizeof(*keys));
	assert(!g->count || keys);
	for (size_t i = 0; i < g->count; ++i) {
#ifdef SPLIT
		keys[i] = ((uint64_t)g->before[i] << 32) | g->after[i];
#else
		keys[i] = ((uint64_t)g->arcs[i].before << 32) | g->arcs[i].after;
#endif
	}
	if (g->count)
		qsort(keys, g->count, sizeof(*keys), compare_keys);
	trace.edges = g->count;
	for (size_t i = 0; i < g->count; ++i)
		trace.unique += !i || keys[i - 1] != keys[i];
	free(keys);
}

void audit_header(void)
{
	printf(",arcs,pairs,probes,allocs,frees,access_B,arc_B,lookup_B,dep_B,result_B,retained_B");
	const char *names[] = {"decl", "index", "edge", "other", "pub", "total"};
	for (unsigned i = 0; i < CATEGORIES; ++i)
		printf(",%s_used,%s_reserved", names[i], names[i]);
}

void audit_end(void)
{
	size_t capacity = 0;
#if defined(ARENA) || defined(ARRAYS)
	capacity = retained;
#endif
	for (unsigned i = 0; i < TEMP_COUNT; ++i)
		assert(!trace.slots[i].used);
	printf(",%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu",
	trace.edges, trace.unique, trace.probes, trace.calls, trace.frees,
	trace.slots[ACCESSES].reserved, trace.arcs, trace.lookup, trace.published,
	trace.slots[DEPS].used, capacity);
	for (unsigned i = 0; i < CATEGORIES; ++i)
		printf(",%zu,%zu", trace.peak[i].used, trace.peak[i].reserved);
}
#define HEAP_CALL() (++trace.calls)
#else
#define HEAP_CALL() ((void)0)
#endif

#ifdef ARENA
static void *bump(size_t bytes)
{
	size_t alignment = _Alignof(max_align_t);
	if (bytes > SIZE_MAX - sizeof(page_t) - alignment)
		return NULL;
	size_t   aligned = (bytes + alignment - 1) & ~(alignment - 1);
	page_t **page    = current ? &current : &pages;
	/* Start at the current page. Advance through retained pages, appending
	 * when necessary. Page addresses never change during a build. */
	while (*page && aligned > (*page)->size - (*page)->cursor)
		page = &(*page)->next;
	if (!*page) {
		size_t size = aligned < 4096 ? 4096 : aligned;
		HEAP_CALL();
		*page = malloc(sizeof(page_t) + size);
		if (!*page)
			return NULL;
		**page = (page_t){.size = size};
		retained += sizeof(page_t) + size;
	}
	current = *page;
	void *p = (unsigned char *)current->data + current->cursor;
	current->cursor += aligned;
	return p;
}
#endif

#if defined(AUDIT) || defined(ARENA) || defined(ARRAYS)
void *temp(enum slot key, void *old, size_t count, size_t width, int clear)
{
	if (count > SIZE_MAX / width)
		return NULL;
	size_t bytes = count * width;
#ifdef AUDIT
	if (bytes && ++trace.requests == trace.fail)
		return NULL;
#endif
#if defined(ARENA) || defined(ARRAYS)
	if (!bytes)
		return NULL;
#endif
#ifdef ARRAYS
	if (bytes > buffers[key].capacity) {
		HEAP_CALL();
		void *data = realloc(buffers[key].data, bytes);
		if (!data)
			return NULL;
		retained += bytes - buffers[key].capacity;
		buffers[key].capacity = bytes;
		buffers[key].data     = data;
	}
	void *p = buffers[key].data;
	(void)old;
#elif defined(ARENA)
	void *p = bump(bytes);
	if (!p)
		return NULL;
	if (old) {
		memcpy(p, old, previous[key]);
#ifdef AUDIT
		/* Both the source and its copy exist until growth returns. */
		space_t saved = trace.slots[key];
		trace.slots[key].used += previous[key];
		trace.slots[key].reserved += bytes;
		sample();
		trace.slots[key] = saved;
#endif
	} else
		++active;
	previous[key] = bytes;
#else
	HEAP_CALL();
	void *p = clear ? calloc(count, width) : realloc(old, bytes);
	if (!p && bytes)
		return NULL;
#endif
#if defined(ARENA) || defined(ARRAYS)
	if (clear)
		memset(p, 0, bytes);
#endif
#ifdef AUDIT
	space_t *s = &trace.slots[key];
#ifdef ARRAYS
	s->reserved = buffers[key].capacity;
#else
	s->reserved = bytes;
#endif
	if (clear && key != PHASES && key != QUEUE && key != LOOKUP)
		s->used = bytes;
	sample();
#endif
	return p;
}

void drop(enum slot key, void *p)
{
#ifdef AUDIT
	trace.slots[key].used = 0;
#ifndef ARRAYS
	trace.slots[key].reserved = 0;
#endif
	sample();
#else
	(void)key;
#endif
#ifdef ARENA
	if (p && !--active) {
		for (page_t *page = pages; page; page = page->next)
			page->cursor = 0;
		current = pages;
	}
#elif defined(ARRAYS)
	(void)p;
#else
	trace.frees += p != NULL;
	free(p);
#endif
}
#endif

void reset_workspace(void)
{
#ifdef ARRAYS
	for (unsigned i = 0; i < TEMP_COUNT; ++i)
		free(buffers[i].data);
	memset(buffers, 0, sizeof(buffers));
	retained = 0;
#elif defined(ARENA)
	assert(!active);
	while (pages) {
		page_t *next = pages->next;
		free(pages);
		pages = next;
	}
	current  = NULL;
	retained = 0;
#endif
}
