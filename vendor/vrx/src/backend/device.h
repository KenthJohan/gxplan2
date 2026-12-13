#pragma once
#include "vrx/vrx_buffer.h"

/* Opaque equality keys only. The compiler never dereferences native objects. */
typedef struct {
	const void *texture, *sampler;
} vrx_sampler_pair_t;

typedef struct {
	void    *context;
	uint32_t max_instances;
	bool (*material_size)(const void *context, uint32_t material, uint32_t *count);
	vrx_sampler_pair_t (*pair)(const void *context, uint32_t material, uint32_t slot);
} vrx_device_t;

/* Backend allocation interface. Only the backend interprets native pointers. */
typedef struct {
	void *context;
	void *(*create)(void *context, const vrx_buffer_desc_t *desc);
	void (*destroy)(void *context, vrx_memory_class_t memory, void *native);
} vrx_buffer_ops_t;

/* Monotonic clock shared with the host frame measurement. */
#ifdef VRX_BENCH_NO_COMPILER_TIMERS
static inline uint64_t vrx_now_ns(void)
{
	return 0;
}
#else
uint64_t vrx_now_ns(void);
#endif
