#include "blocks.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
	unsigned cases, feasible, orders, contiguous, crossing, arcs;
} Counts;

/* Number blocks by first occurrence. Either join an existing block or
 * introduce exactly the next number, starting with vertex zero in block zero. */
static void partitions(Partition *p, unsigned at, unsigned blocks, Counts *counts)
{
	if (at == p->graph.vertices) {
		p->blocks    = blocks;
		BlockCheck r = check_blocks(p);
		++counts->cases;
		counts->feasible += r.contiguous != 0;
		counts->orders += r.orders;
		counts->contiguous += r.contiguous;
		counts->crossing += r.crossing;
		counts->arcs += r.arcs;
		return;
	}
	for (unsigned b = 0; b <= blocks; ++b) {
		p->member[at] = b;
		partitions(p, at + 1, blocks + (b == blocks), counts);
	}
}

int main(void)
{
	/* Neither block individually has a path out and back. Together the
	 * two unrelated edges demand opposite orders between blocks. */
	Partition  crossed = {{4, 2, {{0, 1}, {2, 3}}}, 2, {0, 1, 1, 0}};
	BlockCheck r       = check_blocks(&crossed);
	assert(r.orders == 6 && !r.contiguous && r.arcs == 2);
	crossed.blocks    = 3;
	crossed.member[2] = 2;
	assert(check_blocks(&crossed).contiguous);
	crossed.member[2] = 1;
	crossed.member[3] = 2;
	assert(check_blocks(&crossed).contiguous);
	const unsigned bell[] = {1, 1, 2, 5, 15, 52};
	unsigned       total  = 0;
	puts("vertices graphs partitions cases feasible orders contiguous crossing arcs");
	for (unsigned n = 1; n <= 5; ++n) {
		Counts   counts = {0};
		unsigned graphs = 1u << (n * (n - 1) / 2);
		for (unsigned mask = 0; mask < graphs; ++mask) {
			Partition p   = {.graph.vertices = n};
			unsigned  bit = 1;
			for (unsigned a = 0; a < n; ++a)
				for (unsigned b = a + 1; b < n; ++b, bit <<= 1)
					if (mask & bit)
						p.graph.edges[p.graph.count++] = (BlockEdge){a, b};
			partitions(&p, 0, 0, &counts);
			assert(counts.cases == (mask + 1) * bell[n]);
		}
		printf("%u %u %u %u %u %u %u %u %u\n", n, graphs, bell[n], counts.cases, counts.feasible, counts.orders, counts.contiguous, counts.crossing, counts.arcs);
		total += counts.cases;
	}
	assert(total == 54253);
	printf("agreed on %u graph and partition pairs\n", total);
}
