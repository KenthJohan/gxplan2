#include "vrx/vrx_elements.h"
#include "../resources/registry.h"
#include <stdlib.h>
#include <string.h>

/* One change mask describes one page. Readers retain the directory, never
 * a mutable row or a pointer into an ECS table. */
enum { PAGE = 64 };
typedef struct {
	uint64_t           generation;
	vrx_element_desc_t desc;
} entry_t;

typedef struct {
	_Atomic uint32_t references;
	entry_t          entries[PAGE];
} page_t;

typedef struct {
	page_t  *page;
	uint64_t changed;
} block_t;

struct vrx_element_table {
	_Atomic uint32_t references;
	uint32_t         capacity, count;
	bool             published;
	block_t          blocks[];
};

static bool acquire(_Atomic uint32_t *references)
{
	uint32_t count = atomic_load_explicit(references, memory_order_relaxed);
	do {
		if (count == UINT32_MAX)
			return false;
	} while (!atomic_compare_exchange_weak_explicit(references, &count, count + 1, memory_order_relaxed, memory_order_relaxed));
	return true;
}

static void drop(page_t *page)
{
	if (page && atomic_fetch_sub_explicit(&page->references, 1, memory_order_acq_rel) == 1)
		free(page);
}

vrx_element_table_t *vrx_elements_create(uint32_t capacity)
{
	if (!capacity)
		return NULL;
	uint32_t             count = 1 + (capacity - 1) / PAGE;
	vrx_element_table_t *t     = calloc(1, sizeof(*t) + count * sizeof(block_t));
	if (t) {
		atomic_init(&t->references, 1);
		t->capacity = capacity;
		t->count    = count;
	}
	return t;
}

vrx_element_table_t *vrx_elements_edit(const vrx_element_table_t *source)
{
	if (!source->published)
		return NULL;
	vrx_element_table_t *t = vrx_elements_create(source->capacity);
	if (!t)
		return NULL;
	for (uint32_t i = 0; i < t->count; ++i) {
		page_t *page = source->blocks[i].page;
		if (page && !acquire(&page->references)) {
			vrx_elements_release(t);
			return NULL;
		}
		t->blocks[i].page = page;
	}
	return t;
}

bool vrx_elements_publish(vrx_element_table_t *t)
{
	if (t->published)
		return false;
	t->published = true;
	return true;
}

bool vrx_elements_retain(vrx_element_table_t *t)
{
	return t->published && acquire(&t->references);
}

void vrx_elements_release(vrx_element_table_t *t)
{
	if (atomic_fetch_sub_explicit(&t->references, 1, memory_order_acq_rel) != 1)
		return;
	for (uint32_t i = 0; i < t->count; ++i)
		drop(t->blocks[i].page);
	free(t);
}

static const entry_t *lookup(const vrx_element_table_t *t, uint32_t slot)
{
	if (slot >= t->capacity)
		return NULL;
	const page_t *page = t->blocks[slot / PAGE].page;
	return page ? page->entries + slot % PAGE : NULL;
}

const vrx_element_desc_t *vrx_element_get(const vrx_element_table_t *t, vrx_element_handle_t h)
{
	const entry_t *e = lookup(t, h.slot);
	return t->published && e && h.generation && e->generation == h.generation ? &e->desc : NULL;
}

static bool valid(vrx_element_desc_t d)
{
	return d.geometry && d.material && d.pipeline && vrx_pipeline_layout(d.layout);
}

/* Generation zero only matches a vacant destination. Check before
 * detaching a shared page, so rejected edits cannot dirty a range. */
static bool write_entry(vrx_element_table_t *t, vrx_element_handle_t h, entry_t value)
{
	if (t->published || h.slot >= t->capacity)
		return false;
	const entry_t *old = lookup(t, h.slot);
	if ((old ? old->generation : 0) != h.generation)
		return false;
	block_t *block = t->blocks + h.slot / PAGE;
	page_t  *page  = block->page;
	if (!page || atomic_load_explicit(&page->references, memory_order_acquire) > 1) {
		page_t *copy = calloc(1, sizeof(*copy));
		if (!copy)
			return false;
		atomic_init(&copy->references, 1);
		if (page)
			memcpy(copy->entries, page->entries, sizeof(copy->entries));
		drop(page);
		block->page = page = copy;
	}
	page->entries[h.slot % PAGE] = value;
	block->changed |= UINT64_C(1) << (h.slot % PAGE);
	return true;
}

vrx_element_handle_t vrx_element_insert(vrx_element_table_t *t, uint32_t slot, vrx_element_desc_t d)
{
	uint64_t generation = vrx_next_generation();
	if (generation && valid(d) && write_entry(t, (vrx_element_handle_t){0, slot}, (entry_t){generation, d}))
		return (vrx_element_handle_t){generation, slot};
	return (vrx_element_handle_t){0};
}

bool vrx_element_update(vrx_element_table_t *t, vrx_element_handle_t h, vrx_element_desc_t d)
{
	return h.generation && valid(d) && write_entry(t, h, (entry_t){h.generation, d});
}

bool vrx_element_remove(vrx_element_table_t *t, vrx_element_handle_t h)
{
	return h.generation && write_entry(t, h, (entry_t){0});
}

static uint32_t boundary(const vrx_element_table_t *t, uint32_t first, bool changed)
{
	while (first < t->capacity) {
		uint64_t bits    = t->blocks[first / PAGE].changed;
		bits             = (changed ? bits : ~bits) >> (first % PAGE);
		uint32_t advance = bits ? (uint32_t)__builtin_ctzll(bits) : PAGE - first % PAGE;
		if (advance >= t->capacity - first)
			break;
		first += advance;
		if (bits)
			return first;
	}
	return t->capacity;
}

vrx_elements_t vrx_elements_changed(const vrx_element_table_t *t, uint32_t first)
{
	first = boundary(t, first, true);
	return (vrx_elements_t){first, boundary(t, first, false) - first};
}

size_t vrx_elements_bytes(const vrx_element_table_t *t)
{
	size_t bytes = sizeof(*t) + t->count * sizeof(block_t);
	for (uint32_t i = 0; i < t->count; ++i)
		if (t->blocks[i].page)
			bytes += sizeof(page_t);
	return bytes;
}
