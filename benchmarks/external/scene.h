#pragma once
#ifdef VRX_DIRECT_VULKAN
#include "../../vendor/vrx/src/rendering/backend/vulkan/internal.h"
#endif
#include "../flecs/src/Vrx.h"
#include "../support/gpu/grid.h"

enum { VERTEX_DATA = 1,
	INDEX_DATA,
	MATRICES,
	COLOR,
	SAMPLE_BASE };

typedef enum { REPEATED,
	UNIQUE_MESH,
	VARIED,
	ROCKS,
	PAINTER,
	MIXED } Workload;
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
#ifdef VRX_DIRECT_VULKAN
	vkx_placement_t placement;
#endif
	enum { EXPLICIT_PASSES,
		FRESH_GRAPH,
		REUSED_PLAN } recording;
	Addressing addressing;
	Staging    staging;
	bool       indirect, single;
	bool       multipass, reference, threaded, audit;
	unsigned   workers;
	bool       material_order, cache_material, cache_frame, push, shader, slots, broad, host_uniform;
} Controls;
typedef struct {
#ifdef VRX_BENCH_ELEMENTS
	unsigned imports;
#endif
	Controls controls;
#ifdef VRX_BENCH_GROUPING
	enum { ORDINARY,
		STAGED,
		LINEAR,
		COMPACT,
		MESH_ORDER,
		RUNS,
		BINS,
		SINGLE_HEADERS } method;
	enum { HASH,
		SORTED,
		BLOCKS,
		ABA } order;
#ifdef VRX_BENCH_ISOLATED
	size_t scratch;
#endif
	unsigned  materials, cap;
	void     *members;
	unsigned *counts, *cursor;
#endif
	Workload           kind;
	bool               resident, batch, binned;
	Pool              *pool;
	vrx_texture_view_t samples[MATERIALS];
	unsigned           count, meshes, vertices_B, indices_B;
	Instance          *items;
	vertex_t          *vertices;
	uint16_t          *indices;
} SceneInput;

/* Uniform and argument allocations follow physical work. Residency alone
 * says nothing about whether repeated geometry becomes one instanced draw. */
static inline unsigned draw_capacity(const SceneInput *s)
{
	if (!s->resident || !s->batch)
		return s->count;
	switch (s->kind) {
	case REPEATED:
		return 1;
	case MIXED:
		return s->count / 5 + 1;
	case ROCKS:
		return MESHES;
	case VARIED:
		return MATERIALS;
	default:
		return s->count;
	}
}

typedef struct {
	unsigned mesh, material, first, count;
} Draw;

typedef struct {
	uint64_t argument_ns;
	uint64_t prepare, prepare_cpu, begin, pack, record, compile, submit, wall, cpu, latency;
	uint64_t t1, t2, peak, emit, validate, replay, wait, digest;
	unsigned draws;
#ifdef VRX_BENCH_GROUPING
#ifdef VRX_BENCH_ISOLATED
	uint64_t allocate, copy;
#endif
	uint64_t counting, scatter, packet_check, retained, scratch;
	uint64_t resolve, gather, partition, sort, batch_ns;
	unsigned packets, selections, verified, rejects, requests;
#endif
#ifdef VRX_BENCH_ELEMENTS
	uint64_t group;
	unsigned packets, ids;
#endif
#ifdef VRX_DIRECT_VULKAN
	uint64_t           instance;
	vkx_upload_stats_t uploads;
	unsigned           storage_flags, staging_flags;
#endif
} Observation;

typedef struct {
	void (*init)(const SceneInput *);
	void (*render)(const SceneInput *, Observation *);
	void (*read)(uint32_t *);
	void (*fini)(void);
} Renderer;

extern const Renderer native_renderer, managed_renderer, explicit_renderer, vrx_renderer, direct_renderer, bgfx_renderer, vulkan_renderer;
extern uint64_t       plan_ns;
unsigned              bin_opaque(const SceneInput *s, Draw *draws, void *storage, bool scatter_matrices);
unsigned              plan_draws(const SceneInput *s, Draw *draws, void *storage);
void                  wait_device(void);
uint64_t              retained_device_bytes(void);

#ifdef VRX_DIRECT_VULKAN
uint64_t            peak_device_bytes(void);
unsigned            buffer_flags(VkBuffer buffer);
void                bgfx_flush(void);
void                native_setup(const SceneInput *, vrx_backend_t *, vrx_frame_limits_t, vrx_buffer_slice_t *);
void                native_read(uint32_t *);
void                native_close(void);
extern Observation *measuring;
#endif

#ifdef VRX_BENCH_ELEMENTS
unsigned element_audit(const SceneInput *s, const vrx_t2cmd_list_t *list);
#endif

#ifdef VRX_BENCH_GROUPING
extern const uint32_t grouping_vert[];
extern const size_t   grouping_size;
static inline bool    logical(const SceneInput *s) { return s->resident && (s->method < RUNS || s->method == SINGLE_HEADERS); }
void                  grouping_init(SceneInput *s, const char *args);
#ifdef VRX_BENCH_ISOLATED
void compact_record(const SceneInput *s, vrx_frame_t *frame, const vrx_buffer_slice_t *geometry, vrx_gring_slice_t matrices, Observation *o);
#else
void grouping_record(const SceneInput *s, vrx_encoder_t e, const vrx_buffer_slice_t *geometry, vrx_gring_slice_t matrices, Observation *o);
#endif
void  grouping_measure(const SceneInput *s, const vrx_frame_t *frame, const vrx_t2cmd_list_t *list, Observation *o);
void *grouping_audit(const SceneInput *s, const vrx_backend_t *backend, const vrx_t2cmd_list_t *list, const vrx_buffer_slice_t *geometry, Observation *o, unsigned *offset);
void  grouping_download(void *storage, unsigned offset, const void *expected, unsigned bytes);
#endif
