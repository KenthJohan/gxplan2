#pragma once
#include "registry.h"
#include "vrx/vrx_texture.h"
#include <stdatomic.h>

enum { VRX_BINDING_SLOTS = 1u << VRX_SLOT_BITS,
	VRX_PIN_WORDS        = VRX_BINDING_SLOTS / 64 };
typedef struct vrx_binding vrx_binding_t;
typedef struct {
	uint64_t         live[VRX_BINDING_SLOTS];
	_Atomic uint64_t pins[VRX_PIN_WORDS];
	vrx_binding_t   *slots[VRX_BINDING_SLOTS];
	vrx_binding_t   *pending[VRX_FRAMES_IN_FLIGHT][VRX_BINDING_SLOTS];
	unsigned         counts[VRX_FRAMES_IN_FLIGHT];
	void (*destroy)(void *, void *);
	void *context;
} vrx_binding_pool_t;

typedef struct {
	vrx_binding_pool_t pipelines, materials;
	/* Window registrations are immutable from begin through submission. */
	vrx_target_handle_t windows[VRX_MAX_WINDOW_TARGETS];
	bool                windowed;
} vrx_bindings_t;

void vrx_pool_init(vrx_binding_pool_t *pool, void (*destroy)(void *, void *), void *context);
/* On success the material view points into the pinned registration. */
uint64_t vrx_pool_register(vrx_binding_pool_t *pool, void *native, vrx_material_views_t *material);
bool     vrx_pool_views(const vrx_binding_pool_t *pool, uint64_t id, vrx_material_views_t *out);
bool     vrx_pool_release(vrx_binding_pool_t *pool, uint64_t id);
void    *vrx_pool_native(const vrx_binding_pool_t *pool, uint64_t id);
bool     vrx_pool_matches(const vrx_binding_pool_t *pool, unsigned slot, uint64_t id);
void     vrx_pool_end(vrx_binding_pool_t *pool, unsigned slot, const uint64_t *submitted);
void     vrx_pool_complete(vrx_binding_pool_t *pool, unsigned slot);
void     vrx_pool_fini(vrx_binding_pool_t *pool);

static inline unsigned vrx_binding_slot(uint64_t id)
{
	return id & (VRX_BINDING_SLOTS - 1);
}

static inline bool vrx_pool_pinned(const vrx_binding_pool_t *pool, unsigned index)
{
	return (atomic_load_explicit(&pool->pins[index / 64], memory_order_relaxed) >> (index % 64)) & 1;
}

static inline void vrx_pool_pin(vrx_binding_pool_t *pool, unsigned index)
{
	if (!vrx_pool_pinned(pool, index))
		atomic_fetch_or_explicit(&pool->pins[index / 64], UINT64_C(1) << (index % 64), memory_order_relaxed);
}
