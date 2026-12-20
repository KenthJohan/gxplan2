#pragma once
#include <vrx.h>

static vrx_access_t transfer(vrx_version_id_t version, vrx_intent_t intent, uint32_t first, uint32_t bytes)
{
	return (vrx_access_t){.version = version, .stage = VRX_STAGE_TRANSFER, .role = VRX_ACCESS_TRANSFER, .intent = intent, .range = {.kind = VRX_BUFFER_RANGE, .buffer = {.byte_offset = first, .byte_size = bytes}}};
}

static vrx_work_t copy_work(vrx_work_id_t id, vrx_access_t *accesses)
{
	return (vrx_work_t){.id = id, .kind = VRX_WORK_COPY, .accesses = accesses, .access_count = 2};
}
