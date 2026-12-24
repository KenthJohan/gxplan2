#pragma once
#include "vrx/vrx_logical.h"

typedef struct {
	uint64_t id;
	uint32_t index;
} vrx_name_t;

bool     vrx_index_work(const vrx_logical_desc_t *desc, vrx_name_t *names);
bool     vrx_unique_names(vrx_name_t *names, uint32_t count);
uint32_t vrx_find_name(const vrx_name_t *names, uint32_t count, uint64_t id);

/* Indices for IDs already resolved during declaration validation. */
uint32_t vrx_work_index(const vrx_logical_t *logical, vrx_work_id_t id);
uint32_t vrx_version_index(const vrx_logical_t *logical, vrx_version_id_t id);

void vrx_logical_clear(void);
bool vrx_logical_fail(const char *reason, const vrx_work_t *a, vrx_version_id_t x,
const vrx_work_t *b, vrx_version_id_t y);

bool vrx_check_roots(const vrx_logical_t *logical, const vrx_root_t *roots, uint32_t count);
