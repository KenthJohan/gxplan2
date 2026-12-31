#include "views.h"
#include <assert.h>

/* Derive a new list of original occurrences without reading the revision,
 * changed runs, cached keys, run markers or insertion comparator. */
typedef struct {
	const Slot *slot;
	const Draw *draw;
} Occurrence;

enum Field { SEQUENCE,
	DEPTH,
	REVERSE_DEPTH,
	MATERIAL,
	PIPELINE };

static uint64_t field(Occurrence o, unsigned camera, enum Field key)
{
	switch (key) {
	case SEQUENCE:
		return o.draw->sequence;
	case DEPTH:
		return o.draw->depth[camera];
	case REVERSE_DEPTH:
		return UINT32_MAX - o.draw->depth[camera];
	case MATERIAL:
		return o.slot->desc.material;
	case PIPELINE:
		return o.slot->desc.pipeline;
	}
	assert(false);
	return 0;
}

/* Stable single-field passes from least to most significant. */
static void sort(Occurrence list[], unsigned n, unsigned camera, enum Field key)
{
	for (unsigned i = 1; i < n; ++i) {
		Occurrence current = list[i];
		unsigned   j       = i;
		while (j && field(list[j - 1], camera, key) > field(current, camera, key)) {
			list[j] = list[j - 1];
			--j;
		}
		list[j] = current;
	}
}

static bool same_state(vrx_element_desc_t a, vrx_element_desc_t b)
{
	return a.geometry == b.geometry && a.pipeline == b.pipeline && a.material == b.material &&
	       a.layout.stride == b.layout.stride && a.layout.id == b.layout.id && a.layout.alignment == b.layout.alignment;
}

static bool selected(const Member *m, Occurrence o, const Binding *array, unsigned camera)
{
	const Slot *s = o.slot;
	const Draw *d = o.draw;
	if (m->handle.slot != s->handle.slot || m->handle.generation != s->handle.generation || m->entity != s->entity ||
	    !same_state(m->state, s->desc) || m->interval != d->interval || m->sequence != d->sequence || m->depth != d->depth[camera] ||
	    m->generation != array->generation || m->owner != array->owner || m->version != array->version ||
	    m->first != d->first || m->count != d->count)
		return false;
	for (unsigned j = 0; j < d->count; ++j) {
		unsigned index = d->first + j;
		Record   r     = m->record[j];
		if (r.local != j || r.offset != array->base + index * s->desc.layout.stride || r.value != array->value[index])
			return false;
	}
	return true;
}

bool matches_rebuild(const Inputs *inputs, unsigned camera, const View *actual)
{
	unsigned pos = 0;
	for (unsigned b = 0; b < INTERVALS; ++b) {
		Occurrence list[SLOTS * DRAWS];
		unsigned   n = 0;
		for (unsigned i = 0; i < SLOTS; ++i) {
			const Slot *s = inputs->slot + i;
			for (unsigned j = 0; j < s->count; ++j) {
				const Draw *d = s->draw + j;
				if (d->interval == b && (d->visible & (1u << camera)))
					list[n++] = (Occurrence){s, d};
			}
		}
		assert(b != EFFECT_INTERVAL || n <= 1);
		sort(list, n, camera, SEQUENCE);
		for (unsigned i = 1; i < n; ++i)
			assert(list[i - 1].draw->sequence != list[i].draw->sequence);
		if (policy[b] == VRX_PHASE_FRONT_TO_BACK || policy[b] == VRX_PHASE_OPAQUE)
			sort(list, n, camera, DEPTH);
		if (policy[b] == VRX_PHASE_BACK_TO_FRONT)
			sort(list, n, camera, REVERSE_DEPTH);
		if (policy[b] == VRX_PHASE_OPAQUE || policy[b] == VRX_PHASE_UNORDERED) {
			sort(list, n, camera, MATERIAL);
			sort(list, n, camera, PIPELINE);
		}
		for (unsigned i = 0; i < n; ++i, ++pos) {
			Occurrence     o     = list[i];
			const Binding *a     = &inputs->array[camera][o.draw->array];
			bool           start = !i || list[i - 1].draw->array != o.draw->array || !same_state(list[i - 1].slot->desc, o.slot->desc);
			if (pos == actual->count || actual->rows[pos].starts != start || !selected(actual->rows + pos, o, a, camera))
				return false;
		}
	}
	return pos == actual->count;
}
