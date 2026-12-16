#pragma once
#include <vrx.h>
#include <assert.h>
#include <SDL3/SDL_timer.h>
#include <pthread.h>
#include <time.h>

/* Reuse persistent threads for all stages. Rotate job assignments, or
 * deliberately delay one worker in rejection and completion tests. */
enum { POOL_LIMIT = 8 };
typedef struct {
	struct test_pool *pool;
	unsigned          id;
	bool              ok;
	uint64_t          start, finish;
} test_lane_t;
typedef struct test_pool {
	pthread_barrier_t barrier;
	pthread_t         threads[POOL_LIMIT];
	test_lane_t       lanes[POOL_LIMIT];
	vrx_executor_t    executor;
	vrx_compile_job_t job;
	void             *context;
	unsigned          count, rotation, calls, fail_call;
	bool              stop, delay, profile;
	uint64_t          startup, dispatch, join, imbalance, longest;
	uint64_t          previous_call, last_call, latency_ns;
} test_pool_t;

static void barrier(test_pool_t *p)
{
	int rc = pthread_barrier_wait(&p->barrier);
	assert(!rc || rc == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void *test_worker(void *arg)
{
	test_lane_t *lane = arg;
	test_pool_t *p    = lane->pool;
	barrier(p);
	for (;;) {
		barrier(p);
		if (p->stop)
			return NULL;
		if (lane->id < p->count) {
			uint32_t i = (lane->id + p->rotation) % p->count;
			if (p->profile)
				lane->start = SDL_GetTicksNS();
			if (p->delay && !lane->id)
				nanosleep(&(struct timespec){.tv_nsec = 500000}, NULL);
			lane->ok = p->job(p->context, i);
			if (p->profile)
				lane->finish = SDL_GetTicksNS();
		}
		barrier(p);
	}
}

static bool dispatch(void *user, uint32_t count, vrx_compile_job_t job, void *context)
{
	test_pool_t *p = user;
	assert(count && count <= p->executor.workers);
	p->job     = job;
	p->context = context;
	p->count   = count;
	if (p->delay || p->profile)
		++p->rotation;
	uint64_t before = p->profile ? SDL_GetTicksNS() : 0;
	/* Model a fixed dispatch cost without a scheduler-dependent sleep. */
	if (p->latency_ns) {
		assert(p->profile);
		while (SDL_GetTicksNS() - before < p->latency_ns) {
		}
	}
	barrier(p);
	barrier(p);
	uint64_t after = p->profile ? SDL_GetTicksNS() : 0;
	uint64_t first = after, last = before, longest = 0, shortest = UINT64_MAX;
	bool     ok = ++p->calls != p->fail_call;
	for (unsigned i = 0; i < count; i++) {
		test_lane_t *lane = &p->lanes[i];
		ok &= lane->ok;
		if (!p->profile)
			continue;
		uint64_t duration = lane->finish - lane->start;
		if (duration > longest)
			longest = duration;
		if (duration < shortest)
			shortest = duration;
		if (lane->start < first)
			first = lane->start;
		if (lane->finish > last)
			last = lane->finish;
	}
	p->dispatch += first - before;
	p->join += after - last;
	p->longest += longest;
	if (p->profile) {
		p->imbalance += longest - shortest;
		p->previous_call = p->last_call;
		p->last_call     = after - before;
	}
	p->context = NULL;
	return ok;
}

static void pool_init(test_pool_t *p, uint32_t count)
{
	assert(count && count <= POOL_LIMIT);
	uint64_t start = SDL_GetTicksNS();
	p->executor    = (vrx_executor_t){count, p, dispatch};
	assert(!pthread_barrier_init(&p->barrier, NULL, count + 1));
	for (unsigned i = 0; i < count; i++) {
		p->lanes[i] = (test_lane_t){.pool = p, .id = i};
		assert(!pthread_create(&p->threads[i], NULL, test_worker, &p->lanes[i]));
	}
	barrier(p);
	p->startup = SDL_GetTicksNS() - start;
}

static void pool_fini(test_pool_t *p)
{
	p->stop = true;
	barrier(p);
	for (unsigned i = 0; i < p->executor.workers; i++)
		assert(!pthread_join(p->threads[i], NULL));
	assert(!pthread_barrier_destroy(&p->barrier));
}
