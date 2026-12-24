#pragma once
/* Untimed, single-coordinator builds only. Track requested storage, not
 * allocator size classes. Keep intervals to separate scratch from blocks
 * still owned by a successful plan at return. */
#include <stdlib.h>

typedef struct {
	void    *address;
	size_t   bytes;
	unsigned first, end;
} block_t;

static block_t  blocks[4096];
static unsigned used, event;
static bool     tracing;

static void add_block(void *ptr, size_t bytes)
{
	if (!tracing || !bytes)
		return;
	assert(ptr && used < SDL_arraysize(blocks));
	blocks[used++] = (block_t){ptr, bytes, ++event, 0};
}

static void drop_block(void *ptr)
{
	if (!ptr || !tracing)
		return;
	for (unsigned j = used; j > 0; --j) {
		block_t *b = blocks + j - 1;
		if (!b->end && b->address == ptr) {
			b->end = ++event;
			return;
		}
	}
}

extern __typeof__(malloc)  __real_malloc;
extern __typeof__(calloc)  __real_calloc;
extern __typeof__(realloc) __real_realloc;
extern __typeof__(free)    __real_free;

void *__wrap_malloc(size_t size)
{
	void *p = __real_malloc(size);
	add_block(p, size);
	return p;
}

void *__wrap_calloc(size_t count, size_t size)
{
	void *p = __real_calloc(count, size);
	add_block(p, count * size);
	return p;
}

void *__wrap_realloc(void *old, size_t size)
{
	drop_block(old);
	void *p = __real_realloc(old, size);
	add_block(p, size);
	return p;
}

void __wrap_free(void *p)
{
	drop_block(p);
	__real_free(p);
}

static void space_report(bool setup)
{
	static ptrdiff_t all[2 * SDL_arraysize(blocks) + 2], temporary[SDL_arraysize(all)];
	size_t           retained = 0, peak = 0, scratch = 0;
	for (unsigned i = 0; i < used; ++i) {
		block_t b = blocks[i];
		all[b.first] += b.bytes;
		if (b.end)
			all[b.end] -= b.bytes;
		else if (setup)
			retained += b.bytes;
		if (b.end || !setup) {
			temporary[b.first] += b.bytes;
			if (b.end)
				temporary[b.end] -= b.bytes;
		}
	}
	size_t live = 0, temp = 0;
	for (unsigned i = 1; i <= event; ++i) {
		live += all[i];
		temp += temporary[i];
		if (live > peak)
			peak = live;
		if (temp > scratch)
			scratch = temp;
		all[i] = temporary[i] = 0;
	}
	assert(!setup || (live == retained && !temp));
	printf("allocations=%u peak_requested_B=%zu temporary_B=%zu plan_B=%zu\n", used, peak, scratch, retained);
	used = event = 0;
}
