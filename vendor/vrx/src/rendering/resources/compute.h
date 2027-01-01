#pragma once
#include "bindings.h"

typedef struct vrx_compute_registry {
	vrx_binding_pool_t   pool;
	vrx_compute_limits_t limits;
	uint32_t             reads[VRX_BINDING_SLOTS], writes[VRX_BINDING_SLOTS];
} vrx_compute_registry_t;

bool vrx_compute_groups(const vrx_compute_limits_t *limits, const uint32_t groups[3]);
bool vrx_pin_dispatch(vrx_resources_t *, vrx_compute_registry_t *, const vrx_work_group_t *, vrx_scheduled_dispatch_t *);
