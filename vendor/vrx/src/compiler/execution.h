#pragma once
#include "../graph/execution.h"
#include <stdatomic.h>

struct vrx_execution_plan {
	_Atomic uint32_t         references;
	uint64_t                 revision;
	struct vrx_declarations *storage;
	vrx_graph_definition_t   definition;
	vrx_logical_desc_t       desc;
	vrx_logical_t           *logical;
	vrx_execution_t        **executions;
	vrx_graph_t            **graphs;
	vrx_plan_schedule_t     *schedules;
	uint32_t                 published;
};

/* The same single-target contract applies to both lowering paths. */
bool vrx_physical_color(const vrx_work_t *work, vrx_version_id_t *stored, vrx_color_attachment_t *color);
