#include "views.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const vrx_phase_order_t policy[INTERVALS] = {VRX_PHASE_OPAQUE, VRX_PHASE_OPAQUE, VRX_PHASE_STRICT,
VRX_PHASE_STRICT, VRX_PHASE_BACK_TO_FRONT, VRX_PHASE_FRONT_TO_BACK, VRX_PHASE_UNORDERED};

typedef struct {
	unsigned removed, added, shifted, rows, groups, records;
} Counts;

static bool earlier(const Member *a, const Member *b)
{
	if (a->interval != b->interval)
		return a->interval < b->interval;
	switch (policy[a->interval]) {
	case VRX_PHASE_OPAQUE:
	case VRX_PHASE_UNORDERED:
		if (a->state.pipeline != b->state.pipeline)
			return a->state.pipeline < b->state.pipeline;
		if (a->state.material != b->state.material)
			return a->state.material < b->state.material;
		if (policy[a->interval] == VRX_PHASE_OPAQUE && a->depth != b->depth)
			return a->depth < b->depth;
		break;
	case VRX_PHASE_FRONT_TO_BACK:
	case VRX_PHASE_BACK_TO_FRONT:
		if (a->depth != b->depth)
			return policy[a->interval] == VRX_PHASE_FRONT_TO_BACK ? a->depth < b->depth : a->depth > b->depth;
		break;
	case VRX_PHASE_STRICT:
		break;
	}
	return a->sequence < b->sequence;
}

/* In a total order only the new row and its successor acquire a
 * different predecessor. Deleting a row changes only the successor. */
static void mark(View *v, unsigned i)
{
	if (i == v->count)
		return;
	Member *b = v->rows + i;
	if (!i) {
		b->starts = true;
		return;
	}
	const Member *a = b - 1;
	b->starts       = a->interval != b->interval || a->state.pipeline != b->state.pipeline ||
	            a->state.material != b->state.material || a->state.geometry != b->state.geometry ||
	            a->state.layout.id != b->state.layout.id || a->state.layout.stride != b->state.layout.stride ||
	            a->state.layout.alignment != b->state.layout.alignment ||
	            a->owner != b->owner || a->version != b->version || a->generation != b->generation;
}

static void refresh(View *v, unsigned camera, const Binding arrays[], const vrx_element_table_t *revision,
unsigned slot, const Slot *replacement, Counts *counts)
{
	/* Retract every occurrence of the old source, even on a key hit. */
	for (unsigned i = v->count; i; --i) {
		Member *m = v->rows + i - 1;
		if (m->handle.slot == slot) {
			counts->shifted += v->count - i;
			++counts->removed;
			memmove(m, m + 1, (v->count - i) * sizeof(*m));
			--v->count;
			mark(v, i - 1);
		}
	}
	for (unsigned j = 0; j < replacement->count; ++j) {
		const Draw *d = replacement->draw + j;
		if (!(d->visible & (1u << camera)))
			continue;
		const vrx_element_desc_t *desc = vrx_element_get(revision, replacement->handle);
		assert(desc && d->array < ARRAYS && d->count && d->count <= INSTANCES && d->first + d->count <= ELEMENTS);
		const Binding *a      = arrays + d->array;
		Member         m      = {.handle = replacement->handle, .entity = replacement->entity, .state = *desc, .interval = d->interval, .sequence = d->sequence, .depth = d->depth[camera], .owner = a->owner, .version = a->version, .generation = a->generation, .first = d->first, .count = d->count};
		unsigned       offset = a->base + desc->layout.stride * m.first;
		for (unsigned k = 0; k < m.count; ++k, offset += desc->layout.stride)
			m.record[k] = (Record){k, offset, a->value[m.first + k]};
		unsigned i = 0;
		while (i < v->count && earlier(v->rows + i, &m))
			++i;
		assert(v->count < SLOTS * DRAWS);
		counts->shifted += v->count - i;
		++counts->added;
		memmove(v->rows + i + 1, v->rows + i, (v->count - i) * sizeof(m));
		v->rows[i] = m;
		++v->count;
		mark(v, i);
		mark(v, i + 1);
	}
}

enum Edit { INSERT,
	REMOVE,
	MATERIAL_CHANGE,
	REPLACE,
	EQUAL_REPLACE,
	OTHER_ARRAY,
	KINDS };
static const char *names[] = {"insert", "remove", "material", "replace", "equal", "other_array"};

typedef struct {
	Inputs               inputs;
	View                 views[VIEWS];
	vrx_element_table_t *revision;
} Snapshot;

typedef struct {
	Snapshot current;
	unsigned steps, edits[KINDS];
	Counts   counts[VIEWS];
} Trial;

/* Sequence runs against slot order. Multiple draws can read the same
 * range or leave gaps between ranges. Equal depth spans different geometry.
 * The last slot owns a single isolated effect. */
static Slot occupant(unsigned i, unsigned variant, uint64_t entity)
{
	unsigned       key         = i + variant;
	Slot           s           = {.entity = entity, .desc = {1 + key % 2, 1 + key % 3, 1 + key / 9 % 2, {1, 64, 64}}, .count = 1 + (i % 4 == 0)};
	unsigned       intervals[] = {OPAQUE, AFTER_CUT, PAINTER, ALPHA, FRONT, FREE_ORDER};
	unsigned       interval    = intervals[i / 12];
	const unsigned masks[]     = {3, 3, 3, 1, 2};
	unsigned       visible     = masks[key % 5];
	if (i == SLOTS - 1)
		interval = EFFECT_INTERVAL;
	/* Include A B A in each ordinary interval at equal state and
	 * depth. Slot 0 contributes two occurrences of the same range. */
	bool triple = !variant && i % 12 < 3;
	if (triple)
		s.desc.pipeline = s.desc.material = 1;
	for (unsigned j = 0; j < s.count; ++j) {
		Draw *d = s.draw + j;
		*d      = (Draw){.interval = interval, .sequence = 1000 * (interval + 1) - 3 * i + j, .visible = visible, .depth = {key % 3, UINT32_MAX - key % 3}, .array = key / 6 % ARRAYS, .first = key % 4, .count = 1 + key % INSTANCES};
		if (triple) {
			d->array    = 0;
			d->first    = i % 12 == 2 ? 5 : 0;
			d->visible  = 3;
			d->depth[0] = d->depth[1] = 42;
			d->count                  = INSTANCES;
		}
	}
	return s;
}

static void verify(const Snapshot *s, unsigned step)
{
	for (unsigned v = 0; v < VIEWS; ++v)
		if (!matches_rebuild(&s->inputs, v, s->views + v)) {
			fprintf(stderr, "rebuild mismatch at edit %u view %u\n", step, v);
			abort();
		}
}

static void change(Trial *t, enum Edit kind, unsigned i)
{
	Snapshot            *s    = &t->current;
	Slot                *slot = s->inputs.slot + i;
	Slot                 old  = *slot;
	vrx_element_table_t *next = vrx_elements_edit(s->revision);
	assert(next && (kind == INSERT) == !old.handle.generation);
	++t->steps;
	++t->edits[kind];
	if (kind != INSERT && kind != MATERIAL_CHANGE)
		assert(vrx_element_remove(next, old.handle));
	if (kind == REMOVE)
		*slot = (Slot){0};
	else if (kind == MATERIAL_CHANGE) {
		slot->desc.material = 1 + slot->desc.material % 3;
		assert(vrx_element_update(next, old.handle, slot->desc));
	} else {
		if (kind == INSERT || kind == REPLACE)
			*slot = occupant(i, kind == INSERT ? 0 : 1 + t->steps % 5, t->steps);
		else {
			slot->entity = t->steps;
			if (kind == OTHER_ARRAY)
				for (unsigned j = 0; j < slot->count; ++j)
					slot->draw[j].array ^= 1;
		}
		slot->handle = vrx_element_insert(next, i, slot->desc);
		assert(slot->handle.slot == i && slot->handle.generation && slot->handle.generation != old.handle.generation);
	}
	assert(vrx_elements_publish(next));
	if (old.handle.generation) {
		const vrx_element_desc_t *prior = vrx_element_get(s->revision, old.handle);
		assert(prior && prior->material == old.desc.material);
		assert(!!vrx_element_get(next, old.handle) == (kind == MATERIAL_CHANGE));
	}
	vrx_elements_release(s->revision);
	s->revision        = next;
	vrx_elements_t run = vrx_elements_changed(next, 0);
	assert(run.first == i && run.count == 1 && !vrx_elements_changed(next, i + 1).count);
	for (unsigned v = 0; v < VIEWS; ++v) {
		View   *view = &s->views[v];
		Counts *c    = &t->counts[v];
		refresh(view, v, s->inputs.array[v], next, run.first, s->inputs.slot + run.first, c);
		c->rows += view->count;
		for (unsigned j = 0; j < view->count; ++j) {
			c->groups += view->rows[j].starts;
			c->records += view->rows[j].count;
		}
	}
	verify(s, t->steps);
}

/* Each fault starts from the same two identical selections, differing
 * only in sequence. Even the other typed owner carries the same values. */
static void mutations(const Snapshot *s, unsigned camera, vrx_element_handle_t stale)
{
	const View *v = s->views + camera;
	assert(v->count == 2 && v->rows[0].starts && !v->rows[1].starts);
	assert(v->rows[0].handle.generation != stale.generation);
	const Binding *other = s->inputs.array[camera] + 1;
	for (unsigned i = 0; i < 13; ++i) {
		View    bad = *v;
		Member *m   = bad.rows + 1;
		switch (i) {
		case 0:
			m->handle = stale;
			break;
		case 1:
			--m->entity;
			break;
		case 2:
			++m->generation;
			break;
		case 3:
			++m->version;
			break;
		case 4:
			m->owner = other->owner;
			break;
		case 5:
			m->sequence = bad.rows[0].sequence;
			break;
		case 6:
			bad.rows[0].sequence = m->sequence;
			m->sequence          = v->rows[0].sequence;
			break;
		case 7:
			--bad.count;
			break;
		case 8:
			m->starts = true;
			break;
		case 9:
			m->record[2].local = 0;
			break;
		case 10:
			m->record[0].offset += 64;
			break;
		case 11:
			--m->count;
			break;
		case 12:
			++m->first;
			break;
		}
		assert(!matches_rebuild(&s->inputs, camera, &bad));
	}
}

/* A revision with zero description writes is insufficient evidence for
 * reuse. On a private copy change visibility or a depth tie in one view. */
static void view_only(const Snapshot *s, bool hide)
{
	Snapshot next = *s;
	next.revision = vrx_elements_edit(s->revision);
	assert(next.revision && vrx_elements_publish(next.revision));
	assert(!vrx_elements_changed(next.revision, 0).count);
	unsigned i = hide ? 0 : 36;
	Draw    *d = next.inputs.slot[i].draw;
	if (hide)
		d->visible &= ~1u;
	else
		d->depth[0] = UINT32_MAX;
	assert(!matches_rebuild(&next.inputs, 0, next.views));
	assert(matches_rebuild(&next.inputs, 1, next.views + 1));
	refresh(next.views, 0, next.inputs.array[0], next.revision, i, next.inputs.slot + i, &(Counts){0});
	if (!hide) {
		/* The changed alpha draw must move ahead of its tied peers. */
		unsigned j = 0;
		while (j < next.views[0].count && next.views[0].rows[j].interval != ALPHA)
			++j;
		assert(j < next.views[0].count && next.views[0].rows[j].sequence == d->sequence);
		assert(s->views[0].rows[j].sequence != d->sequence);
	}
	verify(&next, 0);
	vrx_elements_release(next.revision);
}

int main(void)
{
	Trial     t = {0};
	Snapshot *s = &t.current;
	s->revision = vrx_elements_create(SLOTS);
	assert(s->revision && vrx_elements_publish(s->revision));
	for (unsigned v = 0; v < VIEWS; ++v)
		for (unsigned a = 0; a < ARRAYS; ++a) {
			Binding *b = &s->inputs.array[v][a];
			*b         = (Binding){.owner = 4 + a, .base = 2048 * v + 512 * a, .version = 100 + v * ARRAYS + a, .generation = 300 + v};
			for (unsigned j = 0; j < ELEMENTS; ++j)
				b->value[j] = 7 + j / 2;
		}
	verify(s, 0);
	change(&t, INSERT, 0);
	vrx_element_handle_t old = s->inputs.slot[0].handle;
	change(&t, EQUAL_REPLACE, 0);
	for (unsigned v = 0; v < VIEWS; ++v)
		mutations(s, v, old);
	change(&t, OTHER_ARRAY, 0);
	for (unsigned v = 0; v < VIEWS; ++v) {
		View bad = s->views[v];
		for (unsigned j = 0; j < bad.count; ++j) {
			Member        *m = bad.rows + j;
			const Binding *a = &s->inputs.array[v][0];
			assert(m->version != a->version && m->owner != a->owner);
			m->version = a->version;
			m->owner   = a->owner;
			for (unsigned k = 0; k < m->count; ++k) {
				assert(m->record[k].value == a->value[m->first + k]);
				m->record[k].offset = a->base + 64 * (m->first + k);
			}
		}
		assert(!matches_rebuild(&s->inputs, v, &bad));
	}
	change(&t, OTHER_ARRAY, 0);
	change(&t, INSERT, 12);
	for (unsigned v = 0; v < VIEWS; ++v) {
		View bad = s->views[v];
		assert(bad.rows[2].starts);
		bad.rows[2].starts = false;
		assert(!matches_rebuild(&s->inputs, v, &bad));
	}
	change(&t, INSERT, 2);
	change(&t, INSERT, 1);
	/* Moving B to another material joins the A runs. Returning B to
	 * its old key splits them in the middle, despite later insertion. */
	assert(s->views[0].rows[2].starts);
	change(&t, MATERIAL_CHANGE, 1);
	assert(!s->views[0].rows[1].starts);
	change(&t, MATERIAL_CHANGE, 1);
	change(&t, MATERIAL_CHANGE, 1);
	assert(s->views[0].rows[2].starts);
	change(&t, REMOVE, 1);
	assert(!s->views[0].rows[1].starts);
	for (unsigned j = 0; j < SLOTS; ++j) {
		unsigned i = (23 * j) % SLOTS;
		if (!s->inputs.slot[i].count)
			change(&t, INSERT, i);
	}
	view_only(s, true);
	view_only(s, false);
	/* Keep the old handle map, occurrences and both views over two
	 * rounds of slot reuse. Only immediate descendants consume a delta. */
	Snapshot saved      = *s;
	unsigned checkpoint = t.steps;
	for (unsigned v = 0; v < VIEWS; ++v)
		assert(vrx_elements_retain(saved.revision));
	for (unsigned i = 0; i < SLOTS; ++i)
		change(&t, MATERIAL_CHANGE, i);
	for (unsigned i = 0; i < SLOTS; ++i)
		change(&t, EQUAL_REPLACE, (i * 43) % SLOTS);
	for (unsigned i = SLOTS; i; --i)
		change(&t, REPLACE, i - 1);
	verify(&saved, checkpoint);
	for (unsigned v = 0; v < VIEWS; ++v) {
		for (unsigned i = 0; i < SLOTS; ++i) {
			Slot                     *prior = saved.inputs.slot + i;
			const vrx_element_desc_t *d     = vrx_element_get(saved.revision, prior->handle);
			assert(d && d->material == prior->desc.material && !vrx_element_get(s->revision, prior->handle));
		}
		vrx_elements_release(saved.revision);
	}
	/* Reproducible interleaved edits including vacant-slot reinsertion. */
	uint32_t seed = 73;
	for (unsigned j = 0; j < 1024; ++j) {
		seed           = seed * 1664525u + 1013904223u;
		unsigned  i    = (seed >> 8) % SLOTS;
		enum Edit kind = s->inputs.slot[i].count ? REMOVE + (seed >> 30) : INSERT;
		change(&t, kind, i);
	}
	for (unsigned i = 0; i < SLOTS; ++i)
		if (s->inputs.slot[i].count)
			change(&t, REMOVE, i);
	vrx_elements_release(s->revision);
	printf("edits=%u rebuilds=%u retained_views=%u faults=%u view_only=2\n", t.steps, t.steps * VIEWS, VIEWS, 15 * VIEWS);
	for (unsigned i = 0; i < KINDS; ++i)
		printf("%s%s=%u", i ? " " : "", names[i], t.edits[i]);
	putchar('\n');
	for (unsigned v = 0; v < VIEWS; ++v) {
		Counts c = t.counts[v];
		assert(!s->views[v].count && c.removed == c.added);
		printf("view=%u runs=%u members=%u records=%u removed=%u added=%u shifted=%u\n",
		v, c.groups, c.rows, c.records, c.removed, c.added, c.shifted);
	}
}
