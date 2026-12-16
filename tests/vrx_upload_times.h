#pragma once
#include <stdint.h>
#include <stdbool.h>

/* GNU linker probes in the offscreen experiment only. */
typedef struct {
	uint64_t wait, validate, replay, submit;
} upload_times_t;
extern upload_times_t upload_times;

#ifdef VRX_BENCH_REPLAY
typedef enum { FIXED_STATE,
	GEOMETRY_STATE,
	MATERIAL_STATE,
	PIPELINE_STATE,
	VERTEX_ONLY,
	INDEX_ONLY,
	NEITHER } replay_state_t;
extern replay_state_t replay_state;
extern bool           direct_sdl;
#endif
