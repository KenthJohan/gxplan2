#pragma once
#include "vrx/vrx_logical.h"

/* Indices for IDs already resolved during declaration validation. */
uint32_t vrx_work_index(const vrx_logical_t *logical, vrx_work_id_t id);
uint32_t vrx_version_index(const vrx_logical_t *logical, vrx_version_id_t id);

bool vrx_logical_fail(const char *reason, const vrx_work_t *a, vrx_version_id_t x,
const vrx_work_t *b, vrx_version_id_t y);
