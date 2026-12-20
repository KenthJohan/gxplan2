#pragma once

#include "../vrx_t2.h"

/* Try to extend the pending copy with its immediate successor in the
 * same dependency interval. Flush pending at every interval boundary. */
bool vrx_coalesce_upload(vrx_t2cmd_upload_buffer_t *pending, const vrx_t2cmd_upload_buffer_t *next);

/* One frozen pre-render interval. Start at logical request zero.
 * Optimized planning consumes the sealed table suffix in a single step.
 * Reference planning visits every request, including generated tables. */
bool vrx_next_upload(const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode,
uint32_t *cursor, vrx_t2cmd_upload_buffer_t *out);

typedef struct {
	vrx_t2cmd_copy_buffer_t command;
	uint32_t                after_passes;
} vrx_device_copy_t;

typedef struct {
	vrx_t2cmd_upload_buffer_t *commands;
	size_t                     capacity, count;
	vrx_device_copy_t         *device;
	uint32_t                   device_count, device_capacity;
} vrx_copy_plan_t;
bool vrx_plan_copies(vrx_copy_plan_t *copies, const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode);
