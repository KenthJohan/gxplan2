/* Time allocation and lookup separately. No writes, draw recording or replay. */
#include "resources/upload.h"
#include <SDL3/SDL_timer.h>
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

enum { N     = 10000,
	BYTES    = N * 80,
	REQUESTS = N + 3 };
static vrx_gring_allocator_t ring;
#ifdef BITMAP
static vrx_transforms_t transforms;
#else
static const vrx_layout_t layout = {1, 64, 64};
#endif

static uint64_t lookup(const uint32_t *indices)
{
#ifndef BITMAP
	vrx_useful_range_t owner = {0};
#endif
	unsigned hits  = 0;
	uint64_t start = SDL_GetTicksNS();
	for (unsigned i = 0; i < N; i++) {
#ifdef BITMAP
		hits += vrx_matrix_owned(&transforms, indices[i]);
#else
		hits += vrx_matrix_owned(ring.uploads, layout, indices[i], &owner);
#endif
	}
	uint64_t end = SDL_GetTicksNS();
	assert(hits == N);
	return end - start;
}

int main(void)
{
	vrx_frame_limits_t limits = {BYTES + 512, 256, 256, BYTES, REQUESTS};
	void              *base   = aligned_alloc(256, limits.staging_bytes);
	assert(base && vrx_gring_allocator_init(&ring, &limits));
	uint32_t sequential[N], permuted[N];
	for (unsigned i = 0; i < N; i++) {
		sequential[i] = BYTES / 64 + i;
		permuted[i]   = BYTES / 64 + (7919 * i) % N;
	}
	size_t fixed = sizeof(*ring.uploads);
#ifdef BITMAP
	assert(vrx_transforms_init(&transforms, &ring));
	fixed += sizeof(transforms);
	size_t reserved = transforms.capacity;
#else
	size_t reserved = REQUESTS * sizeof(*ring.uploads->owners);
#endif
	puts("reservations,sample,plan_B,request_B,reserved_B,active_B,reset_ns,allocate_ns,sequential_ns,permuted_ns");
	for (int trial = -1; trial < 101; ++trial) {
		for (unsigned arrays = 1; arrays <= N; arrays *= 100) {
			uint64_t start = SDL_GetTicksNS();
#ifdef BITMAP
			assert(vrx_transforms_begin(&transforms, 1, base));
#else
			assert(vrx_gring_begin(&ring, 1, base));
#endif
			uint64_t ready = SDL_GetTicksNS();
			unsigned count = N / arrays;
			for (unsigned i = 0; i < arrays; ++i) {
				vrx_gring_slice_t s;
#ifdef BITMAP
				assert(vrx_transforms_alloc(&transforms, count, &s));
#else
				assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, count, layout}, &s));
#endif
				assert(s.request == i && s.destination.byte_offset == BYTES + i * count * 64 && s.destination.byte_size == count * 64);
			}
			uint64_t end = SDL_GetTicksNS();
			assert(ring.uploads->used.count == arrays && ring.uploads->used.useful == N * 64);
#ifdef BITMAP
			size_t active = reserved;
#else
			assert(ring.uploads->used.owners == arrays);
			size_t active = arrays * sizeof(*ring.uploads->owners);
#endif
			uint64_t seq  = lookup(sequential);
			uint64_t perm = lookup(permuted);
			if (trial >= 0)
				printf("%u,%d,%zu,%zu,%zu,%zu,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
				arrays, trial, fixed, sizeof(*ring.uploads->requests), reserved, active, ready - start, end - ready, seq, perm);
		}
	}
#ifdef BITMAP
	vrx_transforms_fini(&transforms);
#endif
	vrx_gring_allocator_fini(&ring);
	free(base);
}
