#pragma once
/* Shared T0 fixture for the declaration test and Milestone 9 execution.
 * The draw is named first. Empty output still publishes both words. */
#include <vrx.h>

enum {
	VISIBLE       = 41,
	VISIBLE_COUNT = 32,
	OVERFLOW      = 9,
	CAMERA        = 80,
	CULL          = 99,
	DRAW_VISIBLE  = 17,
	CAPACITY      = 8,
	RECORD_BYTES  = 16
};

static const vrx_prefix_t visibility      = {.records = VISIBLE, .count = VISIBLE_COUNT, .overflow = OVERFLOW, .capacity = CAPACITY, .stride = RECORD_BYTES};
static const vrx_access_t visible_reads[] = {
{.version = VISIBLE_COUNT, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT},
{.version = VISIBLE, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ_PREFIX, .count = VISIBLE_COUNT}};
static const vrx_access_t camera_read       = {.version = CAMERA, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_UNIFORM};
static const vrx_work_t   visibility_work[] = {
{.id = DRAW_VISIBLE, .name = "Draw visible", .kind = VRX_WORK_RENDER, .accesses = visible_reads, .access_count = 2, .render = &(const vrx_render_group_t){0}, .requirements = VRX_REQUIRE_INDIRECT | VRX_REQUIRE_INDIRECT_COUNT, .observable = true},
{.id = CULL, .name = "Cull", .kind = VRX_WORK_COMPUTE, .accesses = &camera_read, .access_count = 1, .prefix = &visibility, .requirements = VRX_REQUIRE_COMPUTE, .scratch_bytes = 256, .scratch_alignment = 16}};
static const vrx_logical_pass_t visibility_pass = {
.id          = 400,
.phases      = &(const vrx_logical_phase_t){.id = 701, .groups = (const vrx_work_id_t[]){DRAW_VISIBLE}, .group_count = 1},
.phase_count = 1};
static const vrx_root_t overflow_readback = {VRX_ROOT_READBACK, OVERFLOW};

static inline vrx_logical_desc_t visibility_desc(vrx_version_t versions[4], vrx_buffer_slice_t camera)
{
	versions[0] = (vrx_version_t){.id = VISIBLE, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = CAPACITY * RECORD_BYTES}};
	versions[1] = (vrx_version_t){.id = OVERFLOW, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = 4}};
	versions[2] = (vrx_version_t){.id = VISIBLE_COUNT, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = 4}};
	versions[3] = (vrx_version_t){.id = CAMERA, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = camera}};
	return (vrx_logical_desc_t){.versions = versions, .version_count = 4, .passes = &visibility_pass, .pass_count = 1, .work = visibility_work, .work_count = 2, .roots = &overflow_readback, .root_count = 1};
}
