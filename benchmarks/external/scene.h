#pragma once
#include "../flecs/src/Vrx.h"
#include "../support/gpu/grid.h"

typedef enum { REPEATED,
	UNIQUE_MESH,
	VARIED,
	ROCKS,
	PAINTER } Workload;
typedef enum {
	SLICES      = 0,
	FIRST_INDEX = 1,
	BASE_VERTEX = 2,
	PACKED      = FIRST_INDEX | BASE_VERTEX
} Addressing;
typedef enum { HOST_CACHED,
	HOST_UNCACHED,
	DEVICE_MAPPED,
	DEVICE_COPY } Staging;
typedef struct {
	Addressing addressing;
	Staging    staging;
	bool       material_order, cache_material, cache_frame, push, shader, slots, broad, host_uniform;
} Controls;
typedef struct {
	Controls  controls;
	Workload  kind;
	bool      resident, batch, binned;
	unsigned  count, meshes, vertices_B, indices_B;
	Instance *items;
	vertex_t *vertices;
	uint16_t *indices;
} SceneInput;

typedef struct {
	unsigned mesh, material, first, count;
} Draw;

typedef struct {
	uint64_t prepare, prepare_cpu, begin, pack, record, compile, submit, wall, cpu, latency;
	uint64_t t1, t2, peak;
	unsigned draws;
} Observation;

typedef struct {
	void (*init)(const SceneInput *);
	void (*render)(const SceneInput *, Observation *);
	void (*read)(uint32_t *);
	void (*fini)(void);
} Renderer;

extern const Renderer managed_renderer, explicit_renderer, vrx_renderer, direct_renderer, bgfx_renderer, vulkan_renderer;
unsigned              bin_opaque(const SceneInput *s, Draw *draws, void *storage, bool scatter_matrices);
unsigned              plan_draws(const SceneInput *s, Draw *draws, void *storage);
void                  wait_device(void);
uint64_t              retained_device_bytes(void);
