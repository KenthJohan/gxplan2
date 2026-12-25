#pragma once
#include "vrx/vrx_plan.h"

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

/* One structural analysis, then live storage constraints and order per
 * choice. Each requested output array owns its results on success. */
bool vrx_graph_project(const vrx_logical_t *logical, const vrx_root_set_t *choices, uint32_t count,
vrx_graph_t **graphs, vrx_execution_t **executions);

bool vrx_graph_check_definition(const vrx_graph_definition_t *definition, const vrx_logical_t *logical, vrx_plan_buffer_t *rules, vrx_transient_use_t *storage);
