/* Untimed owner lifetimes. Count each allocation once, even when two
 * directories reach the same page or multiple views share a plan. */
#include "plan_inputs.h"
#include <SDL3/SDL_stdinc.h>
#include <assert.h>
#include <stdio.h>
#include "../gpu/graph/space.h"

static size_t snapshot(const char *stage)
{
	static unsigned previous;
	size_t          live = 0;
	for (unsigned i = 0; i < used; ++i)
		if (!blocks[i].end)
			live += blocks[i].bytes;
	printf("%s allocations=%u held_B=%zu\n", stage, used - previous, live);
	previous = used;
	return live;
}

int main(void)
{
	enum { SLOTS = 100000 };
	tracing                    = true;
	vrx_execution_plan_t *plan = plan_boundary(true);
	assert(plan);
	size_t               plan_bytes = snapshot("plan");
	vrx_element_table_t *old        = vrx_elements_create(SLOTS);
	assert(old);
	vrx_element_desc_t   desc = {1, 1, 1, {0}};
	vrx_element_handle_t h    = vrx_element_insert(old, 0, desc);
	assert(h.generation);
	for (unsigned i = 1; i < SLOTS; ++i)
		assert(vrx_element_insert(old, i, desc).generation);
	assert(vrx_elements_publish(old));
	size_t one = snapshot("published");
	assert(one == plan_bytes + vrx_elements_bytes(old));

	unsigned         cold = used;
	vrx_plan_frame_t readers[2];
	for (unsigned i = 0; i < 2; ++i) {
		readers[i] = vrx_plan_frame_acquire(plan, i);
		assert(readers[i].plan && vrx_elements_retain(old));
	}
	assert(snapshot("readers") == one && used == cold);
	vrx_element_table_t *next = vrx_elements_edit(old);
	assert(next);
	snapshot("edit");
	desc.material++;
	assert(vrx_element_update(next, h, desc) && vrx_elements_publish(next));
	vrx_elements_release(old);
	size_t peak = snapshot("replacement");
	assert(peak > one && vrx_element_get(next, h)->material == 2);
	for (unsigned i = 0; i < 2; ++i) {
		assert(vrx_element_get(old, h)->material == 1);
		vrx_elements_release(old);
		vrx_plan_frame_release(&readers[i]);
		assert(snapshot(i ? "last-release" : "first-release") == (i ? one : peak));
	}
	vrx_elements_release(next);
	vrx_plan_release(plan);
	assert(!snapshot("teardown"));
	tracing = false;
	space_report(false);
}
