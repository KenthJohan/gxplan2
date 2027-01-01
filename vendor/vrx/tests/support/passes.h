#pragma once
#include "../../src/rendering/vrx_t2.h"
#include <assert.h>
#include <string.h>

#ifdef VRX_SEPARATE_PASSES
enum { MERGE_PASSES = 0 };
#else
enum { MERGE_PASSES = 1 };
#endif

/* Locate the ID without assuming that each group opens a physical pass. */
static inline size_t group_id_offset(uint32_t op)
{
	assert(op == VRX_T2OP_BEGIN_GRAPH_PASS || op == VRX_T2OP_NEXT_GRAPH_GROUP);
	return op == VRX_T2OP_BEGIN_GRAPH_PASS ? offsetof(vrx_t2cmd_graph_pass_t, work) : offsetof(vrx_t2cmd_graph_group_t, work);
}
