#include "vrx/vrx_stream.h"
#include "vrx/vrx_gcmd.h"
#include "resources/registry.h"
#include "vrx/vrx_key.h"
#include <SDL3/SDL_timer.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdalign.h>

typedef union {
	long double floating;
	long long   integer;
	void       *pointer;
} vrx_max_align_t;

static inline int vrx_sortentry_cmp(const void *a, const void *b)
{
	uint64_t ka = ((const vrx_sortentry_t *)a)->key;
	uint64_t kb = ((const vrx_sortentry_t *)b)->key;
	return (ka > kb) - (ka < kb);
}

static int vrx_rank_cmp(const void *a, const void *b)
{
	uint64_t ka = VRX_KEY_RANKED(((const vrx_sortentry_t *)a)->key);
	uint64_t kb = VRX_KEY_RANKED(((const vrx_sortentry_t *)b)->key);
	return (ka > kb) - (ka < kb);
}

static vrx_sortentry_t *vrx_alloc_entries(size_t count)
{
	void *entries = NULL;
	if (posix_memalign(&entries, 64, count * sizeof(vrx_sortentry_t)) != 0)
		return NULL;
	return entries;
}

bool vrx_stream_init(vrx_stream_t *s, size_t num_threads, size_t max_cmds_per_thread, size_t arena_bytes)
{
	if (!s)
		return false;
	memset(s, 0, sizeof(*s));
	if (!num_threads || num_threads > (size_t)UINT16_MAX + 1 ||
	    !max_cmds_per_thread || !arena_bytes || arena_bytes > UINT32_MAX ||
	    max_cmds_per_thread > UINT32_MAX / num_threads ||
	    num_threads > SIZE_MAX / sizeof(vrx_tbucket_t) ||
	    num_threads * max_cmds_per_thread > SIZE_MAX / sizeof(vrx_sortentry_t))
		return false;
	s->num_threads = num_threads;
	s->buckets     = (vrx_tbucket_t *)calloc(num_threads, sizeof(vrx_tbucket_t));
	s->sorted_cap  = num_threads * max_cmds_per_thread;
	s->sorted      = vrx_alloc_entries(s->sorted_cap);
	s->scratch     = vrx_alloc_entries(s->sorted_cap);

	if (!s->buckets || !s->sorted || !s->scratch)
		goto fail;
	for (size_t i = 0; i < num_threads; ++i) {
		s->buckets[i].capacity       = max_cmds_per_thread;
		s->buckets[i].indices        = vrx_alloc_entries(max_cmds_per_thread);
		s->buckets[i].arena.capacity = arena_bytes;
		s->buckets[i].arena.buffer   = (uint8_t *)malloc(arena_bytes);
		if (!s->buckets[i].indices || !s->buckets[i].arena.buffer)
			goto fail;
	}
	return true;
fail:
	vrx_stream_fini(s);
	return false;
}

bool vrx_stream_begin(vrx_stream_t *s, vrx_resources_t *resources)
{
	if (!s || !s->buckets || !resources || !vrx_registry_generation(resources))
		return false;
	vrx_stream_clear(s);
	s->resources = resources;
	s->generation = vrx_registry_generation(resources);
	return true;
}

void vrx_stream_clear(vrx_stream_t *s)
{
	for (size_t t = 0; t < s->num_threads; ++t) {
		s->buckets[t].count      = 0;
		s->buckets[t].arena.head = 0;
	}
	s->sorted_count = 0;
	s->sorted_valid = false;
}

void vrx_stream_fini(vrx_stream_t *s)
{
	for (size_t t = 0; s->buckets && t < s->num_threads; ++t) {
		free(s->buckets[t].indices);
		free(s->buckets[t].arena.buffer);
	}
	free(s->buckets);
	free(s->sorted);
	free(s->scratch);
	memset(s, 0, sizeof(*s));
}

static void gather(vrx_stream_t *s, bool ranked)
{
	s->sorted_count = 0;
	for (size_t t = 0; t < s->num_threads; ++t) {
		size_t n = s->buckets[t].count;
		memcpy(s->sorted + s->sorted_count, s->buckets[t].indices, n * sizeof(vrx_sortentry_t));
		s->sorted_count += n;
	}
	s->ranked = ranked;
	s->sorted_valid = true;
}

void vrx_stream_qsort(vrx_stream_t *s)
{
	uint64_t start = SDL_GetTicksNS();
	gather(s, false);
	qsort(s->sorted, s->sorted_count, sizeof(vrx_sortentry_t), vrx_sortentry_cmp);
	s->sort_ns = SDL_GetTicksNS() - start;
}

void vrx_stream_sort_ranked(vrx_stream_t *s)
{
	uint64_t start = SDL_GetTicksNS();
	gather(s, true);
	qsort(s->sorted, s->sorted_count, sizeof(vrx_sortentry_t), vrx_rank_cmp);
	s->sort_ns = SDL_GetTicksNS() - start;
}

static void radix_sort(vrx_stream_t *s)
{
	if (s->sorted_count <= 1)
		return;

	// 2. Single-pass histogram build for all 8 bytes at once (1 read of keys instead of 8!)
	uint32_t hist[8][256] = {0};
	for (size_t i = 0; i < s->sorted_count; ++i) {
		uint64_t k = s->sorted[i].key;
		hist[0][(k >> 0) & 0xFF]++;
		hist[1][(k >> 8) & 0xFF]++;
		hist[2][(k >> 16) & 0xFF]++;
		hist[3][(k >> 24) & 0xFF]++;
		hist[4][(k >> 32) & 0xFF]++;
		hist[5][(k >> 40) & 0xFF]++;
		hist[6][(k >> 48) & 0xFF]++;
		hist[7][(k >> 56) & 0xFF]++;
	}

	// 3. Ping-pong between `s->sorted` and `s->scratch` across the 8 byte passes
	vrx_sortentry_t *src = s->sorted;
	vrx_sortentry_t *dst = s->scratch;

	for (int pass = 0; pass < 8; ++pass) {
		uint32_t *count = hist[pass];

		// Optimization: Skip pass if all entries share the exact same byte value
		// (Very common for upper pass/pipeline bits when few passes are active!)
		bool all_same = false;
		for (int b = 0; b < 256; ++b) {
			if (count[b] == s->sorted_count) {
				all_same = true;
				break;
			}
		}
		if (all_same) {
			continue;
		}

		// Convert counts into exclusive prefix sums (target write offsets)
		uint32_t offset = 0;
		for (int b = 0; b < 256; ++b) {
			uint32_t c = count[b];
			count[b]   = offset;
			offset += c;
		}

		// Scatter entries into sorted order for this byte
		int shift = pass * 8;
		for (size_t i = 0; i < s->sorted_count; ++i) {
			uint8_t byte       = (uint8_t)((src[i].key >> shift) & 0xFF);
			dst[count[byte]++] = src[i];
		}

		// Swap src and dst pointers for the next pass
		vrx_sortentry_t *tmp = src;
		src                  = dst;
		dst                  = tmp;
	}

	// 4. If an odd number of passes ran, copy final result back into `s->sorted`
	if (src != s->sorted) {
		memcpy(s->sorted, src, s->sorted_count * sizeof(vrx_sortentry_t));
	}
}

void vrx_stream_rsort(vrx_stream_t *s)
{
	uint64_t start = SDL_GetTicksNS();
	gather(s, false);
	radix_sort(s);
	s->sort_ns = SDL_GetTicksNS() - start;
}

static bool vrx_stream_submit(vrx_stream_t *s, uint16_t tid, uint64_t key, uint16_t tag, const void *payload, size_t size, size_t align)
{
	if (!s || !s->buckets || tid >= s->num_threads || !payload || align > alignof(vrx_max_align_t))
		return false;
	vrx_tbucket_t *b = &s->buckets[tid];
	if (b->count >= b->capacity || b->arena.head > SIZE_MAX - (align - 1))
		return false;
	size_t aligned = (b->arena.head + align - 1) & ~(align - 1);
	if (aligned > b->arena.capacity || size > b->arena.capacity - aligned)
		return false;
	if (tag == VRX_GCMD_TAG_INDEXED) {
		const vrx_gcmd_indexed_t *cmd = payload;
		if (!vrx_registry_pin(s->resources, s->generation, &cmd->geometry, &cmd->transforms))
			return false;
	} else {
		const vrx_gcmd_array_t *cmd = payload;
		if (!vrx_registry_pin(s->resources, s->generation, &cmd->geometry, NULL))
			return false;
	}
	uint32_t offset = (uint32_t)aligned;

	memcpy(b->arena.buffer + offset, payload, size);
	b->arena.head = aligned + size;

	b->indices[b->count++] = (vrx_sortentry_t){
	.key            = key,
	.payload_offset = offset,
	.thread_id      = tid,
	.tag            = tag,
	};
	return true;
}

bool vrx_stream_submit_indexed(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_indexed_t *cmd)
{
	return vrx_stream_submit(s, tid, key, VRX_GCMD_TAG_INDEXED, cmd, sizeof(*cmd), alignof(vrx_gcmd_indexed_t));
}

bool vrx_stream_submit_array(vrx_stream_t *s, uint16_t tid, uint64_t key, const vrx_gcmd_array_t *cmd)
{
	return vrx_stream_submit(s, tid, key, VRX_GCMD_TAG_ARRAY, cmd, sizeof(*cmd), alignof(vrx_gcmd_array_t));
}

void *vrx_stream_payload(const vrx_stream_t *s, vrx_sortentry_t e)
{
	return s->buckets[e.thread_id].arena.buffer + e.payload_offset;
}
