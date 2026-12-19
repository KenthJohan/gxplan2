#pragma once
#include "vrx/vrx_graph.h"
#include "../logical.h"

/* Dense indices address validated groups. Adjacency links are one-based. */
typedef struct {
	size_t incoming, outgoing, pending;
	bool   live, seen;
} vrx_node_t;

typedef struct {
	uint32_t before, after, reason;
	size_t   incoming, outgoing;
} vrx_arc_t;

typedef struct {
	const vrx_logical_t *logical;
	vrx_node_t          *nodes;
	vrx_arc_t           *arcs;
	size_t               count, capacity;
	uint32_t            *order, *queue;
} vrx_analysis_t;

bool vrx_graph_link(vrx_analysis_t *g, uint32_t before, uint32_t after, uint32_t reason);
bool vrx_graph_reaches(vrx_analysis_t *g, uint32_t before, uint32_t after);
bool vrx_graph_cull(vrx_analysis_t *g);
bool vrx_graph_dependencies(vrx_analysis_t *g);
