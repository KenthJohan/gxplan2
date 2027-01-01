#ifndef WORK_TESTS_BLOCKS_H
#define WORK_TESTS_BLOCKS_H

#include <stdbool.h>

/* Test-only. Vertices and nonempty blocks have dense zero-based names.
 * Input edges are distinct, directed constraints on an already resolved DAG. */
enum { BLOCK_LIMIT = 6,
	EDGE_LIMIT     = BLOCK_LIMIT * (BLOCK_LIMIT - 1) / 2 };

typedef struct {
	unsigned from, to;
} BlockEdge;

typedef struct {
	unsigned  vertices, count;
	BlockEdge edges[EDGE_LIMIT];
} BlockGraph;

typedef struct {
	BlockGraph graph;
	unsigned   blocks, member[BLOCK_LIMIT];
} Partition;

typedef struct {
	unsigned orders, contiguous;
	unsigned first[BLOCK_LIMIT];   /* Lexicographically first topological order. */
	unsigned witness[BLOCK_LIMIT]; /* Expansion from the sparse quotient, if possible. */
	unsigned crossing, arcs;       /* External edges before and after deduplication. */
} BlockCheck;

/* Compare all three methods and check the sparse witness on the input. */
BlockCheck check_blocks(const Partition *p);

#endif
