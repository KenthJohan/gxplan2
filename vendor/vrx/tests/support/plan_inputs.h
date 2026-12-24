#pragma once
#include <vrx.h>

static inline vrx_version_t plan_buffer(uint64_t id, unsigned slot, unsigned bytes, vrx_origin_t origin)
{
	return (vrx_version_t){.id = id, .slot = slot, .origin = origin, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = bytes}};
}

static inline vrx_version_t plan_image(uint64_t id, unsigned slot, vrx_origin_t origin)
{
	return (vrx_version_t){.id = id, .slot = slot, .origin = origin, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = {.mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR}}};
}

static inline vrx_access_t plan_read(uint64_t id, vrx_access_role_t role)
{
	return (vrx_access_t){.version = id, .role = role, .stage = role == VRX_ACCESS_STORAGE ? VRX_STAGE_VERTEX : role == VRX_ACCESS_SAMPLED ? VRX_STAGE_FRAGMENT :
	                                                                                                                                         VRX_STAGE_INPUT};
}

static inline vrx_access_t plan_device(uint64_t id, bool copy, vrx_intent_t intent)
{
	return (vrx_access_t){.version = id, .intent = intent, .stage = copy ? VRX_STAGE_TRANSFER : VRX_STAGE_COMPUTE, .role = copy ? VRX_ACCESS_TRANSFER : VRX_ACCESS_STORAGE};
}

static inline vrx_region_t plan_range(uint32_t offset, uint32_t size)
{
	return (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = {.byte_offset = offset, .byte_size = size}};
}

static inline vrx_attachment_t plan_color(uint64_t input, uint64_t output)
{
	return (vrx_attachment_t){.view = {.mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR},
	.input                          = input,
	.output                         = output,
	.load                           = input ? VRX_LOAD : VRX_CLEAR,
	.clear                          = {0, 0, 1, 1}};
}

/* The copy overwrites [12,24). An entry read bounded to [0,12) may
 * follow it. A fourth vertex needs a different order. A whole-version
 * declaration must put the reader first even on an empty draw list. */
static inline vrx_execution_plan_t *plan_boundary(bool whole)
{
	vrx_version_t versions[]        = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 1, 24, VRX_PRODUCED),
	       plan_buffer(3, 3, 12, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED)};
	versions[1].previous            = 1;
	const vrx_plan_buffer_t rules[] = {{1, {0, 4, 4}, 7}, {2, {0, 4, 4}, 7}};
	vrx_access_t            copy[]  = {plan_device(2, true, VRX_WRITE), plan_device(3, true, VRX_READ)};
	copy[0].range                   = plan_range(12, 12);
	vrx_access_t read               = plan_read(1, VRX_ACCESS_VERTEX);
	if (!whole)
		read.range = plan_range(0, 12);
	const vrx_attachment_t    color  = plan_color(0, 4);
	const vrx_render_group_t  render = {.attachments = &color, .attachment_count = 1};
	const vrx_work_t          work[] = {{.id = 9, .render = &render, .accesses = &read, .access_count = 1},
	         {.id = 1, .kind = VRX_WORK_COPY, .observable = true, .accesses = copy, .access_count = 2}};
	const vrx_logical_phase_t phase  = {1, VRX_PHASE_STRICT, &work[0].id, 1};
	const vrx_logical_pass_t  pass   = {1, &phase, 1};
	const vrx_root_t          root   = {VRX_ROOT_PRESENT, 4};
	const vrx_root_set_t      sets[] = {{&root, 1}, {0}};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = 4, .work = work, .work_count = 2, .passes = &pass, .pass_count = 1, .buffers = rules, .buffer_count = 2, .choices = sets, .choice_count = 2});
}
