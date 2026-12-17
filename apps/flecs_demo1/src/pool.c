#include "Vrx.h"
#include <pthread.h>

/* Two live dispatches suffice for a tick and one rendering stage.
 * Queue pointers stay valid until the submitting thread joins the batch. */
struct Batch {
	Pool             *pool;
	vrx_compile_job_t job;
	void             *arg;
	unsigned          pending;
	uint64_t          end;
	bool              success;
};
typedef struct {
	Batch   *batch;
	unsigned index;
} Work;
struct Pool {
	vrx_executor_t  api;
	pthread_mutex_t lock;
	pthread_cond_t  ready, done;
	pthread_t       threads[LANES];
	Work            queue[2 * LANES];
	Batch           batches[2];
	unsigned        head, size;
	bool            stop;
	uint64_t        busy;
};
static _Thread_local Pool *current;

static void *worker(void *user)
{
	Pool *p = current = user;
	pthread_mutex_lock(&p->lock);
	for (;;) {
		while (!p->size && !p->stop)
			pthread_cond_wait(&p->ready, &p->lock);
		if (p->stop)
			break;
		Work item = p->queue[p->head];
		p->head   = (p->head + 1) % SDL_arraysize(p->queue);
		p->size--;
		Batch *b = item.batch;
		pthread_mutex_unlock(&p->lock);
		uint64_t start = SDL_GetTicksNS();
		bool     ok    = b->job(b->arg, item.index);
		uint64_t end   = SDL_GetTicksNS();
		pthread_mutex_lock(&p->lock);
		p->busy += end - start;
		b->success &= ok;
		if (end > b->end)
			b->end = end;
		if (!--b->pending)
			pthread_cond_broadcast(&p->done);
	}
	pthread_mutex_unlock(&p->lock);
	return NULL;
}

Batch *launch(Pool *p, unsigned count, vrx_compile_job_t job, void *arg)
{
	REQUIRE(count && count <= p->api.workers && current != p);
	pthread_mutex_lock(&p->lock);
	Batch *b = &p->batches[p->batches[0].pool != NULL];
	REQUIRE(!b->pool);
	*b = (Batch){p, job, arg, count, 0, true};
	for (unsigned i = 0; i < count; i++) {
		unsigned tail  = (p->head + p->size++) % SDL_arraysize(p->queue);
		p->queue[tail] = (Work){b, i};
	}
	pthread_cond_broadcast(&p->ready);
	pthread_mutex_unlock(&p->lock);
	return b;
}

static bool wait_for(Batch *b, uint64_t *end)
{
	Pool *p = b->pool;
	pthread_mutex_lock(&p->lock);
	while (b->pending)
		pthread_cond_wait(&p->done, &p->lock);
	*end    = b->end;
	bool ok = b->success;
	b->pool = NULL;
	pthread_mutex_unlock(&p->lock);
	return ok;
}

uint64_t join_batch(Batch *b)
{
	uint64_t end;
	REQUIRE(wait_for(b, &end));
	return end;
}

static bool dispatch(void *user, unsigned count, vrx_compile_job_t job, void *arg)
{
	if (current == user) {
		bool ok = true;
		for (unsigned i = 0; i < count; i++)
			ok &= job(arg, i);
		return ok;
	}
	uint64_t end;
	return wait_for(launch(user, count, job, arg), &end);
}

Pool *pool_create(unsigned workers)
{
	Pool *p = calloc(1, sizeof *p);
	REQUIRE(p && workers && workers <= LANES);
	p->api = (vrx_executor_t){workers, p, dispatch};
	REQUIRE(!pthread_mutex_init(&p->lock, NULL));
	REQUIRE(!pthread_cond_init(&p->ready, NULL));
	REQUIRE(!pthread_cond_init(&p->done, NULL));
	for (unsigned i = 0; i < workers; i++)
		REQUIRE(!pthread_create(p->threads + i, NULL, worker, p));
	return p;
}
void pool_destroy(Pool *p)
{
	pthread_mutex_lock(&p->lock);
	REQUIRE(!p->batches[0].pool && !p->batches[1].pool);
	p->stop = true;
	pthread_cond_broadcast(&p->ready);
	pthread_mutex_unlock(&p->lock);
	for (unsigned i = 0; i < p->api.workers; i++)
		REQUIRE(!pthread_join(p->threads[i], NULL));
	pthread_mutex_destroy(&p->lock);
	pthread_cond_destroy(&p->ready);
	pthread_cond_destroy(&p->done);
	free(p);
}
const vrx_executor_t *executor(Pool *p) { return &p->api; }
uint64_t              pool_busy(Pool *p) { return p->busy; }

static bool nested(void *data, unsigned i)
{
	unsigned *count = data;
	count[i]++;
	return i != 1;
}
static bool outer(void *user, unsigned i)
{
	unsigned counts[LANES] = {0};
	unsigned n             = executor(user)->workers;
	REQUIRE(!dispatch(user, n, nested, counts));
	for (unsigned j = 0; j < n; j++)
		REQUIRE(counts[j] == 1);
	return i < n;
}
void test_pool(void)
{
	Pool  *p    = pool_create(LANES);
	Batch *tick = launch(p, LANES, outer, p);
	REQUIRE(dispatch(p, LANES, outer, p));
	join_batch(tick);
	pool_destroy(p);
}
