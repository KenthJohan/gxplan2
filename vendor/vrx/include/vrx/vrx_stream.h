#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct {
	uint64_t key;
	uint32_t payload_offset;
	uint16_t thread_id;
	uint16_t tag;
} vrx_sortentry_t;

typedef struct {
	uint8_t *buffer;
	size_t   head;
	size_t   capacity;
} vrx_arena_t;

typedef struct {
	vrx_sortentry_t *indices;
	size_t           count;
	size_t           capacity;
	vrx_arena_t      arena;
} vrx_tbucket_t;

typedef struct {
	vrx_tbucket_t *buckets;
	size_t         num_threads;

	vrx_sortentry_t *sorted;
	vrx_sortentry_t *scratch; // Temporary buffer used during radix sort passes
	size_t           sorted_count;
	size_t           sorted_cap;
} vrx_stream_t;

void vrx_stream_init(vrx_stream_t *s, size_t num_threads, size_t max_cmds_per_thread, size_t arena_bytes);
void vrx_stream_clear(vrx_stream_t *s);
void vrx_stream_fini(vrx_stream_t *s);

void vrx_stream_qsort(vrx_stream_t *s);
void vrx_stream_rsort(vrx_stream_t *s);

void vrx_stream_push(vrx_stream_t *s, uint16_t tid, uint64_t key, uint16_t tag, const void *payload, size_t size, size_t align);

void *vrx_stream_payload(const vrx_stream_t *s, vrx_sortentry_t e);
