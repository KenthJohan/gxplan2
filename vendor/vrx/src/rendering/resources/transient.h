#pragma once
#include "registry.h"
#include "vrx/vrx_plan.h"
#include "vrx/vrx_t2.h"

typedef struct {
	vrx_resolved_buffer_t buffer;
	vrx_transient_t       storage;
	void                 *native;
	bool                  exported, alias;
} vrx_transient_binding_t;

typedef struct vrx_transient_frame {
	struct vrx_capacity     *pool;
	vrx_transient_binding_t *bindings;
	uint32_t                 count, capacity;
	uint64_t                 published, retained;
	bool                     independent;
} vrx_transient_frame_t;

static inline uint32_t vrx_transient_index(const vrx_plan_schedule_t *s, uint32_t slot)
{
	for (uint32_t i = 0; i < s->transient_count; i++)
		if (s->transients[i].storage.slot == slot)
			return i + 1;
	return 0;
}

bool                           vrx_transient_bind(vrx_resources_t *r, uint32_t slot, uint64_t generation, const vrx_plan_schedule_t *schedule,
                          const vrx_transient_t *sizes, vrx_transient_stats_t *stats);
void                           vrx_transient_retire(vrx_transient_frame_t *frame, const vrx_buffer_ops_t *ops);
void                           vrx_transient_free(vrx_transient_frame_t *frame, const vrx_buffer_ops_t *ops);
const vrx_transient_binding_t *vrx_transient_output(vrx_output_t key);
