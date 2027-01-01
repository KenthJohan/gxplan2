#pragma once
/* Standalone phase probes link with --wrap=realloc. Keep expected
 * packet order, spans and command checks in the individual probes. */
#include "../../src/rendering/compiler/plan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
	vrx_packet_t         header;
	vrx_indexed_packet_t draw;
} Packet;

static unsigned allocations;

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *ptr, size_t bytes)
{
	++allocations;
	return __real_realloc(ptr, bytes);
}

static Packet indexed(unsigned i, unsigned material, unsigned instances)
{
	return (Packet){
	.header = {.tag = VRX_INDEXED, .sequence = i, .material = material},
	.draw   = {.geometry = {.vertices = {{1}, 0, 60}, .indices = {{2}, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3},
	  .instance_count    = instances,
	  .instance_bytes    = instances * 4,
	  .instance_owner    = 1,
	  .flags             = VRX_GCMD_INDEXED_BATCHABLE}};
}
