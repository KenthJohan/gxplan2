#include "blocks.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Direct oracle. Try even permutations that violate the very first edge.
 * A block occupies an interval iff its span equals its cardinality. */
static bool legal(const BlockGraph *g, const unsigned order[])
{
	unsigned position[BLOCK_LIMIT] = {0};
	for (unsigned i = 0; i < g->vertices; ++i) {
		unsigned v = order[i];
		if (v >= g->vertices || position[v])
			return false;
		position[v] = i + 1;
	}
	for (unsigned i = 0; i < g->count; ++i)
		if (position[g->edges[i].from] >= position[g->edges[i].to])
			return false;
	return true;
}

static bool contiguous(const Partition *p, const unsigned order[])
{
	for (unsigned b = 0; b < p->blocks; ++b) {
		unsigned first = p->graph.vertices, end = 0, count = 0;
		for (unsigned i = 0; i < p->graph.vertices; ++i)
			if (p->member[order[i]] == b) {
				if (!count++)
					first = i;
				end = i + 1;
			}
		if (!count || end - first != count)
			return false;
	}
	return true;
}

static void permutations(const Partition *p, unsigned order[], unsigned length, unsigned used, BlockCheck *result)
{
	if (length == p->graph.vertices) {
		if (legal(&p->graph, order)) {
			if (!result->orders++)
				memcpy(result->first, order, length * sizeof(*order));
			result->contiguous += contiguous(p, order);
		}
		return;
	}
	for (unsigned i = 0; i < p->graph.vertices; ++i)
		if (!(used & (1u << i))) {
			order[length] = i;
			permutations(p, order, length + 1, used | (1u << i), result);
		}
}

/* Linked outgoing edge indices, with count as the end sentinel. */
typedef struct {
	unsigned head[BLOCK_LIMIT], next[EDGE_LIMIT];
} Links;

static Links index_edges(const BlockGraph *g)
{
	Links links = {0};
	for (unsigned v = 0; v < g->vertices; ++v)
		links.head[v] = g->count;
	for (unsigned i = 0; i < g->count; ++i) {
		unsigned u    = g->edges[i].from;
		links.next[i] = links.head[u];
		links.head[u] = i;
	}
	return links;
}

static bool sort(const BlockGraph *g, const Links *links, unsigned queue[])
{
	unsigned degree[BLOCK_LIMIT] = {0}, tail = 0;
	for (unsigned i = 0; i < g->count; ++i)
		++degree[g->edges[i].to];
	for (unsigned i = 0; i < g->vertices; ++i)
		if (!degree[i])
			queue[tail++] = i;
	for (unsigned i = 0; i < tail; ++i)
		for (unsigned e = links->head[queue[i]]; e != g->count; e = links->next[e]) {
			unsigned v = g->edges[e].to;
			if (!--degree[v])
				queue[tail++] = v;
		}
	return tail == g->vertices;
}

/* Bucket a topological order by source block. Its restriction to each
 * bucket already satisfies every internal constraint. Stamp destinations
 * once per bucket, even when several vertices send edges to the same block. */
static bool sparse(const Partition *p, BlockGraph *q, BlockCheck *result)
{
	const BlockGraph *g     = &p->graph;
	Links             links = index_edges(g);
	unsigned          order[BLOCK_LIMIT], head[BLOCK_LIMIT], next[BLOCK_LIMIT], stamp[BLOCK_LIMIT] = {0};
	if (!sort(g, &links, order))
		abort(); /* A cyclic input violates the fixed DAG precondition. */
	for (unsigned b = 0; b < p->blocks; ++b)
		head[b] = g->vertices;
	for (unsigned i = g->vertices; i; --i) {
		unsigned v = order[i - 1], b = p->member[v];
		next[v] = head[b];
		head[b] = v;
	}
	*q = (BlockGraph){.vertices = p->blocks};
	for (unsigned b = 0; b < p->blocks; ++b)
		for (unsigned v = head[b]; v != g->vertices; v = next[v])
			for (unsigned e = links.head[v]; e != g->count; e = links.next[e]) {
				unsigned dest = p->member[g->edges[e].to];
				if (dest == b)
					continue;
				++result->crossing;
				if (stamp[dest] != b + 1) {
					stamp[dest]          = b + 1;
					q->edges[q->count++] = (BlockEdge){b, dest};
				}
			}
	result->arcs = q->count;
	links        = index_edges(q);
	if (!sort(q, &links, order))
		return false;
	unsigned n = 0;
	for (unsigned i = 0; i < p->blocks; ++i)
		for (unsigned v = head[order[i]]; v != g->vertices; v = next[v])
			result->witness[n++] = v;
	return true;
}

typedef bool Matrix[BLOCK_LIMIT][BLOCK_LIMIT];

static void multiply(Matrix left, Matrix right, Matrix product, unsigned rows, unsigned inner, unsigned cols)
{
	for (unsigned i = 0; i < rows; ++i)
		for (unsigned j = 0; j < cols; ++j)
			for (unsigned k = 0; k < inner; ++k)
				product[i][j] |= left[i][k] && right[k][j];
}

/* Build P^T (A P) independently. Compare all entries before computing
 * positive-length reachability. A diagonal entry now means a cycle. */
static bool boolean(const Partition *p, const BlockGraph *q, bool *same)
{
	Matrix   a = {0}, membership = {0}, transpose = {0}, ap = {0}, reach = {0};
	unsigned n = p->graph.vertices, k = p->blocks;
	for (unsigned i = 0; i < p->graph.count; ++i)
		a[p->graph.edges[i].from][p->graph.edges[i].to] = true;
	for (unsigned v = 0; v < n; ++v)
		membership[v][p->member[v]] = transpose[p->member[v]][v] = true;
	multiply(a, membership, ap, n, n, k);
	multiply(transpose, ap, reach, k, n, k);
	Matrix actual = {0};
	for (unsigned i = 0; i < q->count; ++i) {
		BlockEdge edge = q->edges[i];
		assert(!actual[edge.from][edge.to]);
		actual[edge.from][edge.to] = true;
	}
	*same = true;
	for (unsigned i = 0; i < k; ++i) {
		reach[i][i] = false;
		for (unsigned j = 0; j < k; ++j)
			*same &= actual[i][j] == reach[i][j];
	}
	for (unsigned m = 0; m < k; ++m)
		for (unsigned i = 0; i < k; ++i)
			for (unsigned j = 0; j < k; ++j)
				reach[i][j] |= reach[i][m] && reach[m][j];
	for (unsigned i = 0; i < k; ++i)
		if (reach[i][i])
			return false;
	return true;
}

BlockCheck check_blocks(const Partition *p)
{
	const BlockGraph *g = &p->graph;
	assert(g->vertices <= BLOCK_LIMIT && g->count <= EDGE_LIMIT && p->blocks <= g->vertices);
	unsigned order[BLOCK_LIMIT];
	for (unsigned i = 0; i < g->vertices; ++i)
		assert(p->member[i] < p->blocks);
	BlockCheck result = {0};
	permutations(p, order, 0, 0, &result);
	BlockGraph q;
	bool       same, feasible = sparse(p, &q, &result);
	bool       matrix = boolean(p, &q, &same);
	if (!same || matrix != feasible || feasible != (result.contiguous > 0) ||
	    (feasible && (!legal(g, result.witness) || !contiguous(p, result.witness)))) {
		fprintf(stderr, "orders=%u contiguous=%u sparse=%d boolean=%d same_edges=%d blocks=", result.orders, result.contiguous, feasible, matrix, same);
		for (unsigned i = 0; i < g->vertices; ++i)
			fprintf(stderr, "%u", p->member[i]);
		for (unsigned i = 0; i < g->count; ++i)
			fprintf(stderr, " %u->%u", g->edges[i].from, g->edges[i].to);
		fputc('\n', stderr);
		abort();
	}
	return result;
}
