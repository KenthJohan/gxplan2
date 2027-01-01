#include "../src/core/refcount.h"
#include "../src/rendering/compiler/execution.h"
#include "../src/rendering/recording/elements.h"
#include "plan_inputs.h"
#include <assert.h>
#include <pthread.h>
#include <string.h>

/* Track addresses only across release calls, without intervening allocations. */
static struct {
	uintptr_t   address;
	atomic_uint destroyed;
} watched[6];
static unsigned watches;

static void watch(const void *object)
{
	assert(object && watches < sizeof(watched) / sizeof(*watched));
	watched[watches].address   = (uintptr_t)object;
	watched[watches].destroyed = 0;
	++watches;
}

static void check_destruction(void)
{
	for (unsigned i = 0; i < watches; ++i)
		assert(watched[i].destroyed == 1);
	watches = 0;
}

void __real_free(void *);
void __wrap_free(void *ptr)
{
	for (unsigned i = 0; i < watches; ++i)
		if ((uintptr_t)ptr == watched[i].address)
			atomic_fetch_add(&watched[i].destroyed, 1);
	__real_free(ptr);
}

static void limits(void)
{
	_Atomic uint32_t count = UINT32_MAX - 1;
	assert(vrx_refcount_retain(&count) && count == UINT32_MAX);
	assert(!vrx_refcount_retain(&count) && count == UINT32_MAX);
	assert(!vrx_refcount_release(&count) && count == UINT32_MAX - 1);
	count = 2;
	assert(!vrx_refcount_release(&count) && count == 1);
	assert(vrx_refcount_release(&count) && !count);

	/* Reject a nested copy after the plan has captured the work, choices and name. */
	const vrx_work_t     work = {.id = 1, .name = "incomplete", .access_count = 1};
	const vrx_root_set_t root = {0};
	assert(!vrx_plan_compile(&(vrx_graph_definition_t){.work = &work, .work_count = 1, .choices = &root, .choice_count = 1}));
	assert(!strcmp(vrx_logical_error(), "missing declaration array"));

	vrx_execution_plan_t *p = plan_boundary(true);
	assert(p && p->references == 1);
	p->references          = UINT32_MAX;
	vrx_plan_frame_t frame = vrx_plan_frame_acquire(p, 1);
	assert(!frame.plan && !frame.schedule && !frame.revision && !frame.choice);
	assert(!strcmp(vrx_logical_error(), "plan reference limit") && p->references == UINT32_MAX);
	p->references = 1;
	vrx_plan_release(p);
}

typedef struct {
	vrx_element_table_t *table;
	vrx_plan_frame_t     frame;
} reader_t;

static pthread_barrier_t start;

static void *release_reader(void *arg)
{
	reader_t *reader = arg;
	int       result = pthread_barrier_wait(&start);
	assert(!result || result == PTHREAD_BARRIER_SERIAL_THREAD);
	vrx_elements_release(reader->table);
	vrx_plan_frame_release(&reader->frame);
	return NULL;
}

static void revisions(void)
{
	vrx_element_table_t     *old = vrx_elements_create(VRX_ELEMENT_PAGE + 1);
	const vrx_element_desc_t d   = {1, 2, 3, {0}};
	assert(old && !vrx_elements_retain(old) && old->references == 1);
	vrx_element_handle_t h = vrx_element_insert(old, 0, d);
	assert(h.generation && vrx_element_insert(old, VRX_ELEMENT_PAGE, d).generation);
	assert(vrx_elements_publish(old));
	old->references = UINT32_MAX;
	assert(!vrx_elements_retain(old) && old->references == UINT32_MAX);
	old->references = 1;

	/* The first page was retained when the second refused acquisition. */
	vrx_element_page_t *first = old->blocks[0].page, *shared = old->blocks[1].page;
	shared->references = UINT32_MAX;
	assert(!vrx_elements_edit(old));
	assert(first->references == 1 && shared->references == UINT32_MAX);
	shared->references        = 1;
	vrx_element_table_t *edit = vrx_elements_edit(old);
	assert(edit && first->references == 2 && shared->references == 2);
	assert(vrx_element_remove(edit, h) && first->references == 1);
	watch(edit);
	watch(edit->blocks[0].page);
	vrx_elements_release(edit);
	check_destruction();
	assert(shared->references == 1 && vrx_element_get(old, h)->material == d.material);

	vrx_execution_plan_t *plan = plan_boundary(true);
	assert(plan);
	reader_t readers[3];
	for (unsigned i = 0; i < 2; ++i) {
		assert(vrx_elements_retain(old));
		readers[i].table = old;
		readers[i].frame = vrx_plan_frame_acquire(plan, i);
		assert(readers[i].frame.plan);
	}
	edit = vrx_elements_edit(old);
	assert(edit && vrx_element_remove(edit, h) && vrx_elements_publish(edit));
	readers[2].table = edit;
	readers[2].frame = vrx_plan_frame_acquire(plan, 0);
	assert(readers[2].frame.plan && !vrx_element_get(edit, h));
	watch(old);
	watch(edit);
	watch(first);
	watch(edit->blocks[0].page);
	watch(shared);
	watch(plan);
	vrx_elements_release(old);
	vrx_plan_release(plan);
	assert(old->references == 2 && shared->references == 2 && plan->references == 3);
	for (unsigned i = 0; i < 2; ++i) {
		assert(vrx_element_get(readers[i].table, h)->material == d.material);
		assert(readers[i].frame.schedule->graph->live_count == 2 - i);
	}

	/* Two readers race to drop the old directory. Its untouched page
	 * also belongs to the replacement. All three readers hold the plan. */
	pthread_t threads[3];
	assert(!pthread_barrier_init(&start, NULL, 3));
	for (unsigned i = 0; i < 3; ++i)
		assert(!pthread_create(&threads[i], NULL, release_reader, readers + i));
	for (unsigned i = 0; i < 3; ++i)
		assert(!pthread_join(threads[i], NULL));
	assert(!pthread_barrier_destroy(&start));
	check_destruction();
}

int main(void)
{
	limits();
	revisions();
}
