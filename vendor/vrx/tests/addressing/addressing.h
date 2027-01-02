#pragma once
#include "../equivalence/observations.h"
#include "../../src/rendering/backend/internal.h"

/* Snapshot native state when the draw is issued. Offsets are bytes except
 * for the shader record base and the fields of the native draw itself. */
enum { INDEX_DRAWS = 3 };
typedef struct {
	uint64_t vertex_offset, index_offset;
	uint32_t width, base;
	bool     resident;
} IndexBindings;

typedef struct {
	IndexBindings           bindings;
	vrx_indexed_arguments_t args;
	bool                    indirect;
	uint64_t                fetch;
} IndexDraw;

typedef struct {
	uint8_t   indices[ARENA], storage[ARENA];
	IndexDraw draws[INDEX_DRAWS];
	unsigned  count, binds;
} IndexTrace;

void index_upload(IndexTrace *, bool indices, const uint8_t *staging, uint64_t src, uint64_t dst, uint64_t size);
void index_direct(IndexTrace *, IndexBindings, vrx_indexed_arguments_t);
void index_indirect(IndexTrace *, IndexBindings, uint64_t offset);
void capture_indices(const vrx_backend_t *, const vrx_validated_frame_t *, Device, bool first_index, IndexTrace *);
