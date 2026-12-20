#pragma once
#include "copies.h"

static vrx_access_t compute_access(vrx_version_id_t version, vrx_intent_t intent, uint32_t first, uint32_t bytes)
{
	return (vrx_access_t){.version = version, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = intent, .range = {.kind = VRX_BUFFER_RANGE, .buffer = {.byte_offset = first, .byte_size = bytes}}};
}

static vrx_work_t dispatch_work(vrx_work_id_t id, const vrx_dispatch_t *dispatch, const vrx_access_t *uses)
{
	return (vrx_work_t){.id = id, .kind = VRX_WORK_COMPUTE, .dispatch = dispatch, .accesses = uses, .access_count = 2};
}

/* The second transfer is ready before the dispatch by ID, but overwrites
 * the second word of version 3. Both copies are live through export. */
typedef struct {
	vrx_version_t  v[5];
	vrx_access_t   uses[6];
	vrx_work_t     work[3];
	vrx_dispatch_t dispatch;
	vrx_root_t     roots[2];
} compute_fixture_t;

static vrx_logical_desc_t adjacent_updates(compute_fixture_t *f, vrx_compute_handle_t pipeline, const vrx_buffer_handle_t buffers[3])
{
	vrx_region_t extent = {.kind = VRX_BUFFER_RANGE, .buffer = {buffers[1], 0, 16}};
	*f                  = (compute_fixture_t){
	                 .v        = {{.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {buffers[0], 0, 16}}},
	                        {.id = 2, .origin = VRX_IMPORTED_INITIALIZED, .extent = extent},
	                        {.id = 3, .previous = 2, .extent = extent}, {.id = 4, .previous = 3, .extent = extent},
	                        {.id = 5, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {buffers[2], 8, 8}}}},
	                 .uses     = {transfer(1, VRX_READ, 4, 4), transfer(3, VRX_WRITE, 4, 4), transfer(1, VRX_READ, 8, 4), transfer(4, VRX_WRITE, 8, 4),
	                     compute_access(3, VRX_READ, 4, 8), compute_access(5, VRX_WRITE, 8, 8)},
	                 .dispatch = {pipeline, {2, 1, 1}},
	                 .roots    = {{VRX_ROOT_EXPORT, 4}, {VRX_ROOT_READBACK, 5}}};
	f->work[0] = copy_work(1, f->uses + 2);
	f->work[1] = dispatch_work(9, &f->dispatch, f->uses + 4);
	f->work[2] = copy_work(3, f->uses);
	return (vrx_logical_desc_t){.versions = f->v, .version_count = 5, .work = f->work, .work_count = 3, .roots = f->roots, .root_count = 2};
}
