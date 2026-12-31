#pragma once
#include "execution.h"
#include "../logical.h"

/* Dense indices address validated groups. Adjacency links are one-based. */
typedef struct {
	size_t incoming, outgoing, pending;
	bool   live, seen;
} vrx_node_t;

typedef struct {
	uint32_t before, after, reasons;
	size_t   incoming, outgoing;
} vrx_arc_t;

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
	vrx_node_t          *nodes;
	vrx_arc_t           *arcs;
	size_t               count, capacity;
	uint32_t            *order, *queue;
	vrx_result_t        *results;
	vrx_use_t           *items;
	struct fragment     *fragments;
	uint32_t             choice;
} vrx_analysis_t;

bool vrx_graph_link(vrx_analysis_t *g, uint32_t before, uint32_t after, unsigned reason);
bool vrx_graph_reaches(vrx_analysis_t *g, uint32_t before, uint32_t after);
bool vrx_graph_cull(vrx_analysis_t *g);
bool vrx_graph_dependencies(vrx_analysis_t *g, const vrx_root_set_t *choices, uint32_t count);
void vrx_graph_free_uses(vrx_analysis_t *g);
bool vrx_graph_select(vrx_analysis_t *g);
bool vrx_graph_lifetimes(vrx_analysis_t *g, vrx_graph_t *graph);
