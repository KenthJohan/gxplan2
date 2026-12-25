#pragma once
#include "../graph/execution.h"
#include <stdatomic.h>
#include "../recording/packet.h"

typedef struct {
	uint32_t slot, length; /* Representative version indices. */
} vrx_binding_class_t;

typedef struct {
	uint32_t *heads, *next; /* One-based chains of declared read indices. */
	size_t    mask;
} vrx_read_index_t;

static inline size_t vrx_read_bucket(const vrx_read_index_t *index, vrx_version_id_t id, vrx_access_role_t role)
{
	return (id ^ (id >> 32) ^ (uint64_t)role * 2654435761u) & index->mask;
}

struct vrx_execution_plan {
	vrx_binding_class_t     *classes;
	vrx_read_index_t        *reads;
	_Atomic uint32_t         references;
	uint64_t                 revision;
	struct vrx_declarations *storage;
	vrx_graph_definition_t   definition;
	vrx_logical_desc_t       desc;
	vrx_logical_t           *logical;
	vrx_plan_buffer_t       *rules; /* Indexed by declaration, including fixed raw inputs. */
	vrx_execution_t        **executions;
	vrx_graph_t            **graphs;
	vrx_plan_schedule_t     *schedules;
	uint32_t                 published, max_operands;
};

/* Track one stored version per attachment across physical passes. */
bool vrx_physical_pass(const vrx_logical_t *logical, const vrx_execution_t *execution, uint32_t first,
vrx_version_id_t *stored, vrx_plan_pass_t *pass);

bool vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot);
bool vrx_check_device_group(const vrx_recording_t *r, const vrx_snapshot_t *snapshot, const vrx_work_group_t *group, uint32_t i);
