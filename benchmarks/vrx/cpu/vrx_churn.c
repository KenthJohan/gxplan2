#include "churn.h"
#include "../../../vendor/vrx/src/recording/packet.h"
#include <inttypes.h>
#include <stdio.h>

static void report(unsigned j, unsigned slot, bool submit, unsigned n, const test_pool_t *pool,
uint64_t inline_ns, uint64_t parallel_ns, size_t packets_per_worker)
{
	printf("%u,%u,%u,%u,%" PRIu64 ",%zu,%zu,%zu,%" PRIu64 ",%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%zu,%zu,%zu,%u\n",
	j, slot, submit, n, list.stats.t1_bytes, (size_t)list.staging_size, list.head, list.capacity, list.stats.peak_bytes, pool->calls, inline_ns, parallel_ns, pool->dispatch, pool->join, pool->startup, sizeof(*pool), sizeof(vrx_worker_t), packets_per_worker * (sizeof(vrx_packet_t) + sizeof(vrx_gcmd_indexed_t)), gpu.created - gpu.released);
}

int main(void)
{
	puts("generation,slot,submitted,draws,t1_B,staging_B,t2_B,capacity_B,working_B,dispatches,inline_ns,parallel_ns,launch_ns,join_ns,startup_ns,pool_B,worker_B,arena_B,live_buffers");

	test_churn(report);
	return 0;
}
