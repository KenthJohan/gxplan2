#pragma once

#include "vrx_gpu_grid.h"
/* One series holds all resource limits and draw work constant. */
typedef enum { GEOMETRY,
	SCALE,
	SMALL,
	SPARSE,
	ALTERNATING,
	GRID,
	FRAGMENTS,
	BUDGET } workload_t;
typedef enum { FULL,
	STATIC_MESH,
	DIRECT,
	BULK,
	SHARED,
	CONDITIONAL,
	PACK,
	FIXED,
	ADAPTIVE } policy_t;
typedef struct {
	const char        *name;
	workload_t         work;
	policy_t           policy;
	unsigned           bytes, groups;
	scene_t            scene;
	vrx_frame_limits_t limits;
} series_t;

typedef struct {
	vrx_compile_stats_t stats;
	upload_times_t      backend;
#ifdef VRX_BENCH_VALIDATION
	vrx_validation_cost_t cost;
#endif
	uint64_t reserve, fill, record, select, repack, compile, cpu, wait, latency, interval;
	unsigned occupied, high, scratch, repacked, failures, t2;
	unsigned used[3], budget[3];
	bool     direct;
} observation_t;
