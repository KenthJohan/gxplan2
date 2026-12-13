#pragma once

#include "vrx/vrx_t2.h"

/* Try to extend the pending copy with its immediate successor in the
 * same dependency interval. Flush pending at every interval boundary. */
bool vrx_coalesce_upload(vrx_t2cmd_upload_buffer_t *pending, const vrx_t2cmd_upload_buffer_t *next);

/* One frozen pre-render interval. Start at cursor zero. */
bool vrx_next_upload(const vrx_gring_allocator_t *ring, vrx_compile_mode_t mode,
uint32_t *cursor, vrx_t2cmd_upload_buffer_t *out);
