#pragma once

/* SDL allocation and completion doubles. Exercise VRX only via public headers. */
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <assert.h>

typedef struct {
	SDL_GPUBufferUsageFlags usage;
	uint32_t                size;
	bool                    released;
} test_buffer_t;

typedef struct {
	test_buffer_t buffers[128];
	unsigned      created, released, transfers, waits, fences, idle;
	bool          fail_wait, fail_idle, mapped;
} test_gpu_t;

extern test_gpu_t gpu;
enum { TEST_ARRAY_PIPELINE = 4 };

static inline vrx_frame_limits_t test_limits(uint32_t bytes)
{
	return (vrx_frame_limits_t){bytes, bytes, bytes, bytes, bytes / 4};
}

void test_backend_init_limits(vrx_backend_t *backend, const vrx_frame_limits_t *limits);

void                test_backend_init(vrx_backend_t *backend, uint32_t capacity);
vrx_buffer_handle_t test_buffer(vrx_backend_t *backend, vrx_buffer_usage_t usage, uint32_t bytes);
void                test_begin(vrx_backend_t *backend, vrx_frame_t *frame);

extern const vrx_frame_desc_t test_desc;
