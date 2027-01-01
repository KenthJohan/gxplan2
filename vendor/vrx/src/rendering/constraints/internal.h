#pragma once
#include "projection.h"
#include "../logical.h"

typedef uint32_t work_index;
#include "../../work/graph/state.h"

typedef vrx_dependency_t        work_edge;
typedef const vrx_work_group_t *work_keys;

static inline vrx_work_id_t work_graph_key(work_keys keys, work_index i)
{
	return keys[i].work->id;
}

#include "../../work/graph/traversal.h"

typedef struct use {
	const vrx_access_t *access;
	uint32_t            node, choice;
	struct use         *next;
} vrx_use_t;

typedef struct {
	const vrx_version_t *version;
	vrx_use_t           *readers, *writers, *roots;
	vrx_use_t           *direct;
	vrx_version_id_t     only_child;
	uint32_t             children;
} vrx_result_t;

typedef struct {
	const vrx_logical_t *logical;
	work_graph           graph;
	vrx_result_t        *results;
	vrx_use_t           *items;
	struct fragment     *fragments;
	uint32_t             choice;
	vrx_graph_output_t   output;
	vrx_projection_t    *projections;
} vrx_analysis_t;

static inline bool vrx_report_graph_exhaustion(vrx_analysis_t *g)
{
	(void)g;
	return vrx_logical_fail("graph allocation failed", NULL, 0, NULL, 0);
}

bool vrx_declare_render_dependencies(vrx_analysis_t *g, vrx_choices_t choices);
bool vrx_seed_render_roots(vrx_analysis_t *g, size_t choice);
bool vrx_resolve_storage_hazards(vrx_analysis_t *g, uint32_t version_count);
void vrx_graph_free_uses(vrx_analysis_t *g);
bool vrx_build_region_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph);
