#pragma once
#include "vrx/vrx_logical.h"

/* Dense declaration index and whether a live outgoing order edge
 * ends the current copy interval. */
typedef struct {
	uint32_t group;
	bool     order_after;
} vrx_step_t;

typedef struct {
	uint32_t   count;
	vrx_step_t steps[];
} vrx_execution_t;

/* The compiler frees the schedule after lowering the borrowed groups. */
vrx_execution_t *vrx_execution_build(const vrx_logical_t *logical);
