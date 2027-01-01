#pragma once
#include "execution.h"
#include "../logical.h"

typedef uint32_t work_index;
#include "../work/graph_state.h"

typedef vrx_dependency_t        work_edge;
typedef const vrx_work_group_t *work_keys;

static inline vrx_work_id_t work_graph_key(work_keys keys, work_index i)
{
	return keys[i].work->id;
}

#include "../work/graph.h"

static inline bool vrx_graph_exhausted(void)
{
	return vrx_logical_fail("graph allocation failed", NULL, 0, NULL, 0);
}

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
} vrx_analysis_t;

bool vrx_graph_cull(vrx_analysis_t *g);
bool vrx_graph_dependencies(vrx_analysis_t *g, const vrx_root_set_t *choices, uint32_t count);
void vrx_graph_free_uses(vrx_analysis_t *g);
bool vrx_graph_select(vrx_analysis_t *g);
bool vrx_graph_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph);
