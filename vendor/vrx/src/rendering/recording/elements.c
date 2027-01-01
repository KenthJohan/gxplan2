#include "elements.h"
#include "../../core/refcount.h"
#include "../resources/registry.h"
#include <stdlib.h>
#include <string.h>

static void drop(vrx_element_page_t *page)
{
	if (page && vrx_refcount_release(&page->references))
		free(page);
}

vrx_element_table_t *vrx_elements_create(uint32_t capacity)
{
	if (!capacity)
		return NULL;
	uint32_t             count = 1 + (capacity - 1) / VRX_ELEMENT_PAGE;
	vrx_element_table_t *t     = calloc(1, sizeof(*t) + count * sizeof(vrx_element_block_t));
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
		vrx_element_page_t *page = source->blocks[i].page;
		if (page && !vrx_refcount_retain(&page->references)) {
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
	return t->published && vrx_refcount_retain(&t->references);
}

void vrx_elements_release(vrx_element_table_t *t)
{
	if (!vrx_refcount_release(&t->references))
		return;
	for (uint32_t i = 0; i < t->count; ++i)
		drop(t->blocks[i].page);
	free(t);
}

static const vrx_element_entry_t *lookup(const vrx_element_table_t *t, uint32_t slot)
{
	if (slot >= t->capacity)
		return NULL;
	const vrx_element_page_t *page = t->blocks[slot / VRX_ELEMENT_PAGE].page;
	return page ? page->entries + slot % VRX_ELEMENT_PAGE : NULL;
}

const vrx_element_desc_t *vrx_element_get(const vrx_element_table_t *t, vrx_element_handle_t h)
{
	const vrx_element_entry_t *e = lookup(t, h.slot);
	return t->published && e && h.generation && e->generation == h.generation ? &e->desc : NULL;
}

static bool valid(vrx_element_desc_t d)
{
	return d.geometry && d.material && d.pipeline && vrx_pipeline_layout(d.layout);
}

/* Generation zero only matches a vacant destination. Check before
 * detaching a shared page, so rejected edits cannot dirty a range. */
static bool write_entry(vrx_element_table_t *t, vrx_element_handle_t h, vrx_element_entry_t value)
{
	if (t->published || h.slot >= t->capacity)
		return false;
	const vrx_element_entry_t *old = lookup(t, h.slot);
	if ((old ? old->generation : 0) != h.generation)
		return false;
	vrx_element_block_t *block = t->blocks + h.slot / VRX_ELEMENT_PAGE;
	vrx_element_page_t  *page  = block->page;
	if (!page || atomic_load_explicit(&page->references, memory_order_acquire) > 1) {
		vrx_element_page_t *copy = calloc(1, sizeof(*copy));
		if (!copy)
			return false;
		atomic_init(&copy->references, 1);
		if (page)
			memcpy(copy->entries, page->entries, sizeof(copy->entries));
		drop(page);
		block->page = page = copy;
	}
	page->entries[h.slot % VRX_ELEMENT_PAGE] = value;
	block->changed |= UINT64_C(1) << (h.slot % VRX_ELEMENT_PAGE);
	return true;
}

vrx_element_handle_t vrx_element_insert(vrx_element_table_t *t, uint32_t slot, vrx_element_desc_t d)
{
	uint64_t generation = vrx_next_generation();
	if (generation && valid(d) && write_entry(t, (vrx_element_handle_t){0, slot}, (vrx_element_entry_t){generation, d}))
		return (vrx_element_handle_t){generation, slot};
	return (vrx_element_handle_t){0};
}

bool vrx_element_update(vrx_element_table_t *t, vrx_element_handle_t h, vrx_element_desc_t d)
{
	return h.generation && valid(d) && write_entry(t, h, (vrx_element_entry_t){h.generation, d});
}

bool vrx_element_remove(vrx_element_table_t *t, vrx_element_handle_t h)
{
	return h.generation && write_entry(t, h, (vrx_element_entry_t){0});
}

static uint32_t boundary(const vrx_element_table_t *t, uint32_t first, bool changed)
{
	while (first < t->capacity) {
		uint64_t bits    = t->blocks[first / VRX_ELEMENT_PAGE].changed;
		bits             = (changed ? bits : ~bits) >> (first % VRX_ELEMENT_PAGE);
		uint32_t advance = bits ? (uint32_t)__builtin_ctzll(bits) : VRX_ELEMENT_PAGE - first % VRX_ELEMENT_PAGE;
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
	size_t bytes = sizeof(*t) + t->count * sizeof(vrx_element_block_t);
	for (uint32_t i = 0; i < t->count; ++i)
		if (t->blocks[i].page)
			bytes += sizeof(vrx_element_page_t);
	return bytes;
}
