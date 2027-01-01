#pragma once

#include "vrx/vrx_elements.h"
#include <stdatomic.h>

/* One change mask describes one page. Readers retain the directory, never
 * a mutable row or a pointer into an ECS table. */
enum { VRX_ELEMENT_PAGE = 64 };
typedef struct {
	uint64_t           generation;
	vrx_element_desc_t desc;
} vrx_element_entry_t;

typedef struct {
	_Atomic uint32_t    references;
	vrx_element_entry_t entries[VRX_ELEMENT_PAGE];
} vrx_element_page_t;

typedef struct {
	vrx_element_page_t *page;
	uint64_t            changed;
} vrx_element_block_t;

struct vrx_element_table {
	_Atomic uint32_t    references;
	uint32_t            capacity, count;
	bool                published;
	vrx_element_block_t blocks[];
};
