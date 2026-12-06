#include "vrx.h"
#include <stdlib.h>

static inline int cmd_sort_cmp(const void *a, const void *b)
{
	uint64_t ka = ((const vrx_sortentry_t *)a)->key;
	uint64_t kb = ((const vrx_sortentry_t *)b)->key;
	return (ka > kb) - (ka < kb);
}

void cmd_stream_init(vrx_stream_t *s, size_t num_threads, size_t max_cmds_per_thread, size_t arena_bytes)
{
	s->num_threads = num_threads;
	s->buckets     = (vrx_tbucket_t *)calloc(num_threads, sizeof(vrx_tbucket_t));
	s->merged_cap  = num_threads * max_cmds_per_thread;
	s->merged      = (vrx_sortentry_t *)malloc(s->merged_cap * sizeof(vrx_sortentry_t));

	for (size_t i = 0; i < num_threads; ++i) {
		s->buckets[i].capacity       = max_cmds_per_thread;
		s->buckets[i].indices        = (vrx_sortentry_t *)malloc(max_cmds_per_thread * sizeof(vrx_sortentry_t));
		s->buckets[i].arena.capacity = arena_bytes;
		s->buckets[i].arena.buffer   = (uint8_t *)malloc(arena_bytes);
	}
}

void cmd_stream_clear(vrx_stream_t *s)
{
	for (size_t t = 0; t < s->num_threads; ++t) {
		s->buckets[t].count      = 0;
		s->buckets[t].arena.head = 0;
	}
}

void cmd_stream_fini(vrx_stream_t *s)
{
	for (size_t t = 0; t < s->num_threads; ++t) {
		free(s->buckets[t].indices);
		free(s->buckets[t].arena.buffer);
	}
	free(s->buckets);
	free(s->merged);
}
