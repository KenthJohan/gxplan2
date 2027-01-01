#pragma once
#include "vrx/vrx_frame.h"

/* Renderer setup and direct compilation accept the same execution contract. */
static inline bool vrx_compile_options_valid(vrx_compile_mode_t mode, const vrx_executor_t *executor)
{
	return (mode == VRX_COMPILE_OPTIMIZED || mode == VRX_COMPILE_REFERENCE) &&
	       (!executor || (executor->workers && executor->dispatch));
}

/* Discard publication while retaining command and compiler storage. */
static inline void vrx_reset_commands(vrx_t2cmd_list_t *list)
{
	list->head          = 0;
	list->ring          = NULL;
	list->generation    = 0;
	list->staging_size  = 0;
	list->plan_revision = 0;
	list->stats         = (vrx_compile_stats_t){0};
}
