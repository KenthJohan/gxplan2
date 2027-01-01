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
vrx_execution_t *vrx_build_compact_schedule(const vrx_logical_t *logical);

typedef struct {
	const vrx_root_set_t *sets;
	uint32_t              count;
} vrx_choices_t;

typedef enum {
	VRX_INSPECTION,
	VRX_COMPACT,
	VRX_PLAN
} vrx_graph_output_t;

/* Work stages one complete product per choice. Only a successful build
 * transfers ownership. A plan requests both views of the same order. */
typedef struct {
	vrx_graph_t     *graph;
	vrx_execution_t *execution;
} vrx_projection_t;

bool vrx_build_render_projections(const vrx_logical_t *logical, vrx_choices_t choices,
vrx_graph_output_t output, vrx_projection_t *projections);
void vrx_projection_free(vrx_projection_t projection);

bool vrx_graph_check_definition(const vrx_graph_definition_t *definition, const vrx_logical_t *logical, vrx_plan_buffer_t *rules, vrx_transient_use_t *storage);
