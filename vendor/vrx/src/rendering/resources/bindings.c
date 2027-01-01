#include "bindings.h"
#include "versions.h"
#include <stdlib.h>
#include <string.h>

struct vrx_binding {
	uint64_t             id;
	void                *native;
	unsigned             references;
	vrx_material_views_t material;
	vrx_texture_view_t   views[];
};

void vrx_pool_init(vrx_binding_pool_t *pool, void (*destroy)(void *, void *), void *context)
{
	pool->destroy = destroy;
	pool->context = context;
	for (unsigned i = 0; i < VRX_PIN_WORDS; i++)
		atomic_init(&pool->pins[i], 0);
}

uint64_t vrx_pool_register(vrx_binding_pool_t *pool, void *native, vrx_material_views_t *material)
{
	vrx_material_views_t input = material ? *material : (vrx_material_views_t){0};
	size_t               count = input.views ? input.count : 0;
	if (count > (SIZE_MAX - sizeof(vrx_binding_t)) / sizeof(vrx_texture_view_t))
		return 0;
	for (size_t j = 0; j < count; ++j)
		if (!input.views[j].texture.id || !vrx_texture_valid(input.views[j]))
			return 0;
	unsigned i = 0;
	while (i < VRX_BINDING_SLOTS && pool->slots[i])
		i++;
	if (i == VRX_BINDING_SLOTS)
		return 0;
	uint64_t generation = vrx_next_generation();
	if (!generation)
		return 0;
	vrx_binding_t *b = malloc(sizeof(*b) + count * sizeof(*b->views));
	if (!b)
		return 0;
	b->native     = native;
	b->references = 1;
	b->material   = (vrx_material_views_t){count ? b->views : NULL, input.count};
	if (count)
		memcpy(b->views, input.views, count * sizeof(*b->views));
	if (material)
		*material = b->material;
	pool->slots[i] = b;
	pool->live[i] = b->id = generation * VRX_BINDING_SLOTS + i;
	return pool->live[i];
}

bool vrx_pool_matches(const vrx_binding_pool_t *pool, unsigned slot, uint64_t id)
{
	return slot < VRX_BINDING_SLOTS && vrx_pool_pinned(pool, slot) && pool->slots[slot]->id == id;
}

void *vrx_pool_native(const vrx_binding_pool_t *pool, uint64_t id)
{
	unsigned i = vrx_binding_slot(id);
	return vrx_pool_matches(pool, i, id) ? pool->slots[i]->native : NULL;
}

bool vrx_pool_views(const vrx_binding_pool_t *pool, uint64_t id, vrx_material_views_t *out)
{
	unsigned i = vrx_binding_slot(id);
	if (!id || !out || pool->live[i] != id)
		return false;
	vrx_material_views_t m = pool->slots[i]->material;
	if (m.count && !m.views)
		return false;
	*out = m;
	return true;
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
void vrx_pool_end(vrx_binding_pool_t *pool, unsigned slot, const uint64_t *submitted)
{
	for (unsigned word = 0; word < VRX_PIN_WORDS; word++) {
		uint64_t pins = atomic_load_explicit(&pool->pins[word], memory_order_relaxed);
		if (!pins)
			continue;
		atomic_store_explicit(&pool->pins[word], 0, memory_order_relaxed);
		for (; pins; pins &= pins - 1) {
			unsigned       i = word * 64 + __builtin_ctzll(pins);
			vrx_binding_t *b = pool->slots[i];
			if (submitted && (submitted[word] & (UINT64_C(1) << (i % 64)))) {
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
