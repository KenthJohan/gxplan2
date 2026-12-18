#include "bindings.h"
#include "registry.h"
#include <stdlib.h>

struct vrx_binding {
	void    *native;
	unsigned references;
};

void vrx_pool_init(vrx_binding_pool_t *pool, void (*destroy)(void *, void *), void *context)
{
	pool->destroy = destroy;
	pool->context = context;
	for (unsigned i = 0; i < VRX_PIN_WORDS; i++)
		atomic_init(&pool->pins[i], 0);
}

uint64_t vrx_pool_register(vrx_binding_pool_t *pool, void *native)
{
	unsigned i = 0;
	while (i < VRX_BINDING_SLOTS && pool->slots[i])
		i++;
	if (i == VRX_BINDING_SLOTS)
		return 0;
	uint64_t generation = vrx_next_generation();
	if (!generation)
		return 0;
	vrx_binding_t *b = malloc(sizeof(*b));
	if (!b)
		return 0;
	*b             = (vrx_binding_t){native, 1};
	pool->slots[i] = b;
	pool->live[i]  = generation * VRX_BINDING_SLOTS + i;
	return pool->live[i];
}

static void drop(vrx_binding_pool_t *pool, vrx_binding_t *b)
{
	if (!--b->references) {
		pool->destroy(pool->context, b->native);
		free(b);
	}
}

bool vrx_pool_release(vrx_binding_pool_t *pool, uint64_t id)
{
	unsigned i = vrx_binding_slot(id);
	if (!id || pool->live[i] != id)
		return false;
	pool->live[i] = 0;
	if (!vrx_pool_pinned(pool, i)) {
		drop(pool, pool->slots[i]);
		pool->slots[i] = NULL;
	}
	return true;
}

/* Producers have joined. Transfer references to the fence before detaching
 * any released slot, so a new generation can reuse its compact T1 index. */
void vrx_pool_end(vrx_binding_pool_t *pool, unsigned slot, bool submitted)
{
	for (unsigned word = 0; word < VRX_PIN_WORDS; word++) {
		uint64_t pins = atomic_load_explicit(&pool->pins[word], memory_order_relaxed);
		if (!pins)
			continue;
		atomic_store_explicit(&pool->pins[word], 0, memory_order_relaxed);
		for (; pins; pins &= pins - 1) {
			unsigned       i = word * 64 + __builtin_ctzll(pins);
			vrx_binding_t *b = pool->slots[i];
			if (submitted) {
				b->references++;
				pool->pending[slot][pool->counts[slot]++] = b;
			}
			if (!pool->live[i]) {
				drop(pool, b);
				pool->slots[i] = NULL;
			}
		}
	}
}

void vrx_pool_complete(vrx_binding_pool_t *pool, unsigned slot)
{
	while (pool->counts[slot])
		drop(pool, pool->pending[slot][--pool->counts[slot]]);
}

void vrx_pool_fini(vrx_binding_pool_t *pool)
{
	for (unsigned i = 0; i < VRX_BINDING_SLOTS; i++)
		if (pool->slots[i])
			drop(pool, pool->slots[i]);
}
