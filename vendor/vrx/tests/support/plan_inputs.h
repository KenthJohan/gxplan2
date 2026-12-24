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
