#include "transient.h"
#include "../../core/array.h"
#include <stdlib.h>

/* A capacity belongs exclusively to a frame slot. A new compile can
 * revisit that slot only after retirement or while still mapped. */
typedef struct vrx_capacity {
	struct vrx_capacity *next;
	vrx_transient_t      storage;
	vrx_buffer_usage_t   usage;
	uint64_t             bytes;
	void                *native;
	bool                 used;
} capacity_t;

static void discard_unused(vrx_transient_frame_t *f, const vrx_buffer_ops_t *ops)
{
	capacity_t **cursor = &f->pool;
	while (*cursor) {
		capacity_t *p = *cursor;
		if (p->used) {
			cursor = &p->next;
			continue;
		}
		*cursor = p->next;
		if (p->storage.height)
			ops->destroy_color(ops->context, p->native);
		else
			ops->destroy(ops->context, VRX_MEMORY_GPU, p->native);
		f->retained -= p->bytes;
		free(p);
	}
}

void vrx_transient_retire(vrx_transient_frame_t *f, const vrx_buffer_ops_t *ops)
{
	f->published = 0;
	for (uint32_t i = 0; i < f->count; i++)
		if (f->bindings[i].alias)
			ops->destroy_color(ops->context, f->bindings[i].native);
	f->count = 0;
	for (capacity_t *p = f->pool; p; p = p->next)
		p->used = false;
	if (f->independent)
		discard_unused(f, ops);
}

void vrx_transient_free(vrx_transient_frame_t *f, const vrx_buffer_ops_t *ops)
{
	vrx_transient_retire(f, ops);
	discard_unused(f, ops);
	free(f->bindings);
}

static bool compatible(vrx_transient_t a, vrx_transient_t b)
{
	return a.width == b.width && a.height == b.height && a.bgra == b.bgra;
}

static uint64_t bytes(const vrx_transient_binding_t *b)
{
	return b->storage.height ? 4ULL * b->storage.width * b->storage.height : b->buffer.bytes;
}

typedef struct {
	uint32_t    first_binding, last_step;
	uint64_t    bytes;
	capacity_t *allocation;
} lane_t;

/* Plan whole-object reuse before allocating. A later larger use can
 * determine the size without replacing storage under an earlier writer. */
static uint32_t pack(const vrx_plan_schedule_t *s, vrx_transient_binding_t *bindings, lane_t *lanes, uint32_t *assignment, vrx_transient_stats_t *stats)
{
	uint32_t count = 0;
	for (;;) {
		uint32_t i = UINT32_MAX;
		for (uint32_t j = 0; j < s->transient_count; j++)
			if (!assignment[j] && s->transients[j].first && (i == UINT32_MAX || s->transients[j].first < s->transients[i].first))
				i = j;
		if (i == UINT32_MAX)
			break;
		const vrx_transient_use_t     *u    = s->transients + i;
		const vrx_transient_binding_t *b    = bindings + i;
		uint64_t                       live = 0;
		for (uint32_t j = 0; j < s->transient_count; j++)
			if (s->transients[j].first <= u->first && s->transients[j].last >= u->first)
				live += bytes(bindings + j);
		if (stats->peak_live < live)
			stats->peak_live = live;
		uint32_t k = 0;
		for (; k < count; k++) {
			const vrx_transient_binding_t *other = bindings + lanes[k].first_binding;
			if (!s->disable_pooling && lanes[k].last_step < u->first && other->buffer.usage == b->buffer.usage && compatible(other->storage, b->storage))
				break;
		}
		if (k == count)
			lanes[count++] = (lane_t){.first_binding = i};
		if (bytes(b) > lanes[k].bytes)
			lanes[k].bytes = bytes(b);
		lanes[k].last_step = u->last;
		assignment[i]      = k + 1;
	}
	return count;
}

static capacity_t *find_capacity(vrx_transient_frame_t *f, const vrx_transient_binding_t *b, uint64_t size)
{
	capacity_t *best = NULL;
	for (capacity_t *p = f->pool; p; p = p->next)
		if (!p->used && p->usage == b->buffer.usage && compatible(p->storage, b->storage) && p->bytes >= size && (!best || p->bytes < best->bytes))
			best = p;
	return best;
}

static capacity_t *acquire(vrx_transient_frame_t *f, const vrx_buffer_ops_t *ops, const vrx_transient_binding_t *b, uint64_t size, vrx_transient_stats_t *stats)
{
	capacity_t *p = calloc(1, sizeof(*p));
	if (!p)
		return NULL;
	p->storage = b->storage;
	p->usage   = b->buffer.usage;
	p->bytes   = size;
	if (p->storage.height) {
		if (ops->create_color)
			p->native = ops->create_color(ops->context, p->storage.width, p->storage.height, p->storage.bgra);
	} else {
		vrx_buffer_desc_t desc = {(uint32_t)size, p->usage, VRX_MEMORY_GPU, "Graph transient"};
		p->native              = ops->create(ops->context, &desc, VRX_LIFETIME_TRANSIENT);
	}
	if (!p->native) {
		free(p);
		return NULL;
	}
	p->next = f->pool;
	f->pool = p;
	f->retained += size;
	stats->allocated += size;
	++stats->misses;
	return p;
}

bool vrx_transient_bind(vrx_resources_t *r, uint32_t slot, uint64_t generation, const vrx_plan_schedule_t *s,
const vrx_transient_t *sizes, vrx_transient_stats_t *stats)
{
	vrx_transient_frame_t  *f        = vrx_registry_transients(r, slot);
	const vrx_buffer_ops_t *ops      = vrx_registry_ops(r);
	vrx_array_result_t      bindings = vrx_array_reserve(f->bindings, &f->capacity, s->transient_count, 0, sizeof(*f->bindings));
	if (bindings.error)
		return false;
	f->bindings = bindings.data;
	vrx_transient_retire(f, ops);
	f->independent = s->disable_pooling;
	if (f->independent)
		discard_unused(f, ops);
	for (uint32_t i = 0; i < s->transient_count; i++) {
		const vrx_transient_use_t *u = s->transients + i;
		vrx_transient_t            t = u->storage;
		uint32_t                   n = u->bytes;
		if (sizes[i].slot) {
			if (n) {
				if (!u->length_parameter || sizes[i].height || sizes[i].width > n || sizes[i].width % 4)
					return false;
				n = sizes[i].width;
			} else {
				if (!sizes[i].height || sizes[i].width > t.width || sizes[i].height > t.height)
					return false;
				t.width  = sizes[i].width;
				t.height = sizes[i].height;
			}
		}
		uint64_t id    = (generation << VRX_SLOT_BITS) | (VRX_BUFFER_SLOTS + i);
		f->bindings[i] = (vrx_transient_binding_t){.buffer = {{id}, n, u->usage}, .storage = t, .exported = u->exported};
	}
	f->count = s->transient_count;
	lane_t   lanes[VRX_TRANSIENT_LIMIT];
	uint32_t assignment[VRX_TRANSIENT_LIMIT] = {0};
	uint32_t count                           = pack(s, f->bindings, lanes, assignment, stats);
	/* Match surviving capacities before freeing obsolete sizes. Never
	 * hold the old and new texture sets simultaneously on resize. */
	for (uint32_t i = 0; i < count; i++) {
		lane_t *l     = lanes + i;
		l->allocation = find_capacity(f, f->bindings + l->first_binding, l->bytes);
		if (l->allocation) {
			l->allocation->used = true;
			++stats->hits;
		}
	}
	discard_unused(f, ops);
	for (uint32_t i = 0; i < count; i++) {
		lane_t *l = lanes + i;
		if (!l->allocation) {
			l->allocation = acquire(f, ops, f->bindings + l->first_binding, l->bytes, stats);
			if (!l->allocation)
				return false;
			l->allocation->used = true;
		}
		stats->bound += l->allocation->bytes;
	}
	for (uint32_t i = 0; i < f->count; i++) {
		if (!assignment[i])
			continue;
		lane_t                  *l = lanes + assignment[i] - 1;
		vrx_transient_binding_t *b = f->bindings + i;
		b->native                  = l->allocation->native;
		if (i == l->first_binding)
			continue;
		++stats->hits;
		if (b->storage.height && ops->alias_color) {
			b->native = ops->alias_color(ops->context, b->native);
			if (!b->native)
				return false;
			b->alias = true;
			++stats->aliases;
		}
	}
	for (uint32_t i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
		stats->retained += vrx_registry_transients(r, i)->retained;
	return true;
}
