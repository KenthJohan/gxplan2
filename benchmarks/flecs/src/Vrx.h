#pragma once
#include <flecs.h>
#include <vrx.h>
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define REQUIRE(x)                                                                       \
	do {                                                                                 \
		if (!(x)) {                                                                      \
			fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #x, SDL_GetError()); \
			exit(1);                                                                     \
		}                                                                                \
	} while (0)

enum { LANES = 8,
	VIEWS    = 2,
	MESHES   = 1000,
	TEXTURES = 10 };
typedef enum { FOREST,
	ASTEROIDS,
	CITY,
	CROWD,
	PARTICLES,
	MIXED_WORLD,
	UI,
	CHURN } Scene;
typedef enum { HANDLES,
	RELATIONS,
	SHARED,
	EXTERNAL,
	HYBRID } Layout;
typedef enum { WHOLE,
	ENTITY,
	BATCH,
	WORKER } Allocation;
typedef enum { ALL,
	FRUSTUM,
	GROUPS } Visibility;
typedef enum { IDLE,
	COMMON,
	SPLIT } Simulation;
typedef struct {
	Scene      scene;
	Layout     layout;
	Allocation allocation;
	Visibility visibility;
	Simulation simulation;
	unsigned   workers, rate;
	bool       grouped, scattered, incremental, reuse;
} Config;

typedef struct {
	unsigned slot;
} Key;
typedef struct {
	unsigned mesh, material;
} Binding;
typedef struct {
	float m[16];
} Matrix;
typedef struct {
	Matrix  world;
	Binding binding;
} Record;
typedef struct {
	const Key     *keys;
	Matrix        *matrices;
	const Binding *bindings;
	Binding        common;
	unsigned       first, count;
} Span;
typedef struct {
	unsigned first, count;
} Range;
typedef struct {
	uint64_t tracking, maintenance, propagation, query, extraction, visibility, packing, recording, compile, submit, wall, cpu, busy, tick, tick_end, tick_interval, latency;
	unsigned migrations, replacements, changed, ranges, longest, tables, allocations, visible;
} Sample;

typedef struct Pool   Pool;
typedef struct Batch  Batch;
Pool                 *pool_create(unsigned workers);
void                  pool_destroy(Pool *pool);
const vrx_executor_t *executor(Pool *pool);
Batch                *launch(Pool *pool, unsigned count, vrx_compile_job_t job, void *arg);
uint64_t              join_batch(Batch *batch);
uint64_t              pool_busy(Pool *pool);
void                  test_pool(void);

typedef struct SimulationState SimulationState;
typedef struct {
	Config           config;
	ecs_world_t     *world;
	ecs_query_t     *query;
	ecs_entity_t    *entities, templates[MESHES], relation, moved;
	Binding         *external;
	unsigned         count, columns, rows, views, tables, step;
	unsigned        *versions, *order;
	Span            *spans;
	Range           *dirty;
	Record          *cache;
	SimulationState *motion;
	Pool            *pool, *simulation;
} World;

typedef struct {
	unsigned           slot, table;
	Binding            binding;
	unsigned           phase, depth;
	Matrix             model;
	uint32_t           instance_owner;
	vrx_buffer_slice_t slice;
} Instance;
typedef struct {
	World            *world;
	vrx_backend_t     backend;
	vrx_frame_t       frame;
	vrx_t2cmd_list_t  list;
	vrx_gring_slice_t vertices, indices, whole;
	Instance         *instances;
	unsigned          count, view, totals[LANES], allocations[LANES];
	bool              reference;
} Frame;

void     world_init(World *w, Config config);
void     world_fini(World *w);
void     update(World *w, Sample *s);
Batch   *begin_tick(World *w, Sample *s);
void     finish_tick(World *w, Sample *s, Batch *batch);
void     check_world(const World *w);
void     extract_range(World *w, Range range);
void     extract(World *w, Sample *s);
void     project(Frame *f, Sample *s);
Instance expected_instance(const World *w, unsigned slot, unsigned view);
bool     in_camera(const World *w, unsigned slot, unsigned view);
void     render(Frame *f, Sample *s, bool audit);
void     graphics_init(void);
void     graphics_fini(void);
void     run_case(Config config, int samples);
#ifdef VRX_FLECS_AUDIT
void audit_frame(const Frame *f);
#endif
