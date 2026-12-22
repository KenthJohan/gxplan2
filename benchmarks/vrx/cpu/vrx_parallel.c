/* Compile one sealed recording under alternate execution strategies. */
#include "pool.h"
#include "test_gpu.h"
#include "../../../vendor/vrx/src/compiler/plan.h"
#include "../../../vendor/vrx/src/backend/internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N   = 100000,
	TRIALS = 101,
	ARENAS = 4 };
typedef enum { RANDOM,
	CONSTANT,
	SKEW,
	MIX,
	SEPARATE,
	CUTS,
	SPREAD,
	UNIQUE,
	LINEAR,
	MATERIAL,
	DEPTH,
	DISTINCT,
	FRAGMENTED,
	HEAVY } shape_t;
static const char *names[] = {"random", "constant", "skew", "mix", "separate", "cuts", "spread", "unique", "linear", "material", "depth", "distinct", "fragmented", "heavy"};
typedef struct {
	uint32_t phase, interval, material, seq, mesh, depth;
} object_t;
static object_t expected[N];

static int compare(const void *x, const void *y)
{
	const object_t *a = x, *b = y;
	if (a->phase != b->phase)
		return a->phase < b->phase ? -1 : 1;
	if (a->interval != b->interval)
		return a->interval < b->interval ? -1 : 1;
	if (a->depth != b->depth)
		return a->depth < b->depth ? -1 : 1;
	if (a->material != b->material)
		return a->material < b->material ? -1 : 1;
	return (a->seq > b->seq) - (a->seq < b->seq);
}

/* Check physical bindings, interval cuts and every logical record. */
static void replay(vrx_backend_t *backend, const vrx_t2cmd_list_t *list, unsigned n, unsigned extra, bool reference)
{
	vrx_validated_frame_t checked;
	assert(!vrx_validate_commands(backend, list, &checked));
	uint32_t material = UINT32_MAX, vertex = UINT32_MAX, base = 0, seen = 0;
	for (size_t pos = 0; pos < list->head;) {
		const uint8_t *cmd = list->buffer + pos;
		uint32_t       op;
		memcpy(&op, cmd, sizeof(op));
		pos += vrx_t2_op_size(op);
		if (op == VRX_T2OP_BIND_MATERIAL) {
			vrx_t2cmd_bind_handle_t bind;
			memcpy(&bind, cmd, sizeof(bind));
			material = bind.handle;
		} else if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t bind;
			memcpy(&bind, cmd, sizeof(bind));
			vertex = bind.slice.byte_offset;
		} else if (op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET) {
			vrx_t2cmd_instance_index_offset_t push;
			memcpy(&push, cmd, sizeof(push));
			base = push.index;
		} else if (op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t draw;
			memcpy(&draw, cmd, sizeof(draw));
			assert(draw.count == 3 && draw.instance_count && draw.instance_count <= n + extra - seen);
			assert(base == 4 * (n + extra) + seen);
			if (reference || extra)
				assert(draw.instance_count == (seen ? 1 : extra + 1));
			const object_t *first = expected + (seen ? seen - extra : 0);
			for (unsigned j = 0; j < draw.instance_count; j++) {
				const object_t *o = extra ? first : first + j;
				seen++;
				assert(first->phase == o->phase && first->interval == o->interval);
				assert(o->material == material && vertex == o->mesh * 60);
				vrx_instance_record_t rec;
				memcpy(&rec, list->ring->mapped_base + (base++) * sizeof(rec), sizeof(rec));
				assert(rec.byte_offset == 64 * (extra ? seen - 1 : o->seq) && rec.sequence == o->seq && rec.local_id == (extra ? j : 0) && !rec.reserved);
			}
		}
	}
	assert(seen == n + extra);
}

enum strategy { SERIAL,
	VALIDATE,
	ORDER,
	BATCH,
	FILL,
	ALL,
	AUTO,
	FRONT,
	FORCED,
	COMPLEXITY,
	BYTES };
static const char *strategies[] = {"serial", "validate", "order", "batch", "fill", "all", "auto", "front", "forced", "complexity", "bytes"};
#ifdef VRX_BENCH_SCHEDULING
#include "vrx_estimate.h"
#endif
static unsigned trials = TRIALS;
static bool     compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, const vrx_executor_t *executor, enum strategy how)
{
#ifdef VRX_BENCH_SCHEDULING
	policy = how;
#endif
	if (how == SERIAL)
		return vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED);
	if (how == AUTO)
		return vrx_frame_compile_parallel(frame, list, VRX_COMPILE_OPTIMIZED, executor);
	if (how >= FRONT) {
		vrx_thresholds_t thresholds = vrx_parallel_thresholds;
		thresholds.emit_workers     = how == FRONT ? UINT32_MAX : how == FORCED ? 0 :
		                                                                          thresholds.emit_workers;
		thresholds.emit             = 0;
		return vrx_compile(frame, list, VRX_COMPILE_OPTIMIZED, executor, thresholds);
	}
	vrx_thresholds_t thresholds = {
	how == VALIDATE || how == ALL ? 0 : UINT32_MAX,
	how == ORDER || how == ALL ? 0 : UINT32_MAX,
	how == BATCH || how == ALL ? 0 : UINT32_MAX,
	how == FILL || how == ALL ? 0 : UINT32_MAX,
	how == ALL ? 0 : UINT32_MAX, 0};
	return vrx_compile(frame, list, VRX_COMPILE_OPTIMIZED, executor, thresholds);
}

/* Bracket the outer wall interval. Includes coordinator and pool CPU,
 * even when a worker wakes only to participate in the barriers. */
static uint64_t process_time(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void measure(test_pool_t *pool, unsigned n, unsigned phases, shape_t shape, unsigned incompatible, const enum strategy *modes, unsigned nmodes)
{
	vrx_backend_t backend;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){N * 80, 256, 256, N * 80, N + 1});
	vrx_frame_t frame;
	unsigned    per = (n + ARENAS - 1) / ARENAS;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){ARENAS, per, per * sizeof(vrx_gcmd_indexed_t)}));
	vrx_phase_desc_t policies[16];
	assert(n && n <= N && phases && phases <= SDL_arraysize(policies));
	assert(shape != SEPARATE || phases > 1);
	assert(shape != SPREAD || n >= phases);
	for (unsigned p = 0; p < phases; p++)
		policies[p].order = shape == DEPTH ? VRX_PHASE_FRONT_TO_BACK : shape == FRAGMENTED ? VRX_PHASE_STRICT :
		                                                                                     VRX_PHASE_OPAQUE;
	bool                         fragmented = shape == FRAGMENTED;
	SDL_GPUTextureSamplerBinding bindings[2][4];
	vrx_sdlgpu_material_t        materials[2];
	if (fragmented) {
		for (unsigned m = 0; m < 2; m++) {
			for (unsigned j = 0; j < 4; j++)
				bindings[m][j] = (SDL_GPUTextureSamplerBinding){(SDL_GPUTexture *)&bindings[m && j % 2][j], (SDL_GPUSampler *)&gpu};
			materials[m] = (vrx_sdlgpu_material_t){bindings[m], 4, NULL};
		}
		vrx_sdlgpu_views(&backend)->materials      = materials;
		vrx_sdlgpu_views(&backend)->material_count = 2;
	}
	vrx_pass_desc_t passes[16];
	unsigned        pass_count = fragmented ? phases : 1;
	for (unsigned p = 0; p < pass_count; p++)
		passes[p] = (vrx_pass_desc_t){.id = p, .phases = policies + p, .phase_count = phases / pass_count};
	assert(vrx_backend_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){passes, pass_count}));
	vrx_gring_slice_t matrices;
	unsigned          extra = shape == HEAVY ? N - n : 0;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, n + extra, {1, 64, 64}}, &matrices));
	memset(matrices.cpu_ptr, 0, (n + extra) * 64);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, N * 60), 0, 60},
	      .indices               = {test_buffer(&backend, VRX_BUFFER_INDEX, N * 6), 0, 6},
	      .vertex_stride         = 20,
	      .index_format          = VRX_INDEX_U16,
	      .count                 = 3},
	.instance_owner = matrices.instance_owner,
	.instances      = {matrices.destination.buffer, 0, 64},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
	for (unsigned j = 0; j < n; j++) {
		unsigned i     = shape >= LINEAR ? j : n - 1 - j;
		uint32_t phase = i % phases;
		if (shape == SKEW && i < n * 9 / 10)
			phase = 0;
		if (shape == SEPARATE)
			phase = i == 0 ? phases - 1 : i % (phases - 1);
		uint32_t rank     = i / phases;
		uint32_t interval = shape == CUTS ? rank / 6250 : 0;
		uint32_t flags    = interval && !(rank % 6250) ? VRX_BOUNDARY_BEFORE : 0;
		uint32_t mesh     = phase * (n / phases) + rank < incompatible;
		if (shape == UNIQUE || shape == DISTINCT)
			mesh = i;
		if (shape == SEPARATE)
			mesh = i == 0;
		/* Permute the ranks within each phase, preserving exact shares. */
		if (shape == SPREAD)
			mesh = (rank * 7919u % (n / phases)) * phases + phase < incompatible;
		uint32_t mat   = shape == CONSTANT ? 0 : ((i * 2654435761u) ^ (i * 796405u >> 8)) >> 24;
		uint32_t depth = shape == DEPTH ? i * 2654435761u : 0;
		if (shape == LINEAR || shape == DISTINCT || shape == DEPTH)
			mat = 0;
		if (shape == HEAVY)
			mat = 0;
		if (fragmented)
			mat = rank % 2;
		if (shape == DISTINCT)
			draw.geometry.indices.byte_offset = i * 6;
		expected[i]                = (object_t){phase, fragmented ? rank : interval, mat, i, mesh, depth};
		draw.instances.byte_offset = (i ? i + extra : 0) * 64;
		if (extra) {
			draw.flags               = VRX_GCMD_INDEXED_LOGICAL_IDS;
			draw.instance_count      = i ? 1 : extra + 1;
			draw.instances.byte_size = 64 * draw.instance_count;
		}
		draw.geometry.vertices.byte_offset = mesh * 60;
		vrx_draw_t meta                    = {.depth = depth, .pass = fragmented ? phase : 0, .phase = fragmented ? 0 : phase, .sequence = i, .material = mat, .flags = flags};
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, i / per), meta, &draw));
	}
	qsort(expected, n, sizeof(*expected), compare);
	vrx_t2cmd_list_t list = {0};
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE));
	replay(&backend, &list, n, extra, true);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	replay(&backend, &list, n, extra, false);
	const vrx_compile_stats_t baseline = list.stats;
	size_t                    bytes = list.head, staging = list.staging_size;
	uint8_t                  *copy = malloc(bytes + staging);
	assert(copy && staging == 80 * (n + extra));
	memcpy(copy, list.buffer, bytes);
	memcpy(copy + bytes, backend.ring.mapped_base, staging);
	for (int trial = -1; trial < (int)trials; trial++) {
		for (unsigned j = 0; j < nmodes; j++) {
			unsigned      step = (trial + 1) / nmodes % 2 ? nmodes - 1 : 1;
			enum strategy how  = modes[(trial + 1 + j * step) % nmodes];
			pool->dispatch = pool->join = pool->imbalance = pool->longest = pool->calls = 0;
			memset(backend.ring.mapped_base + 64 * (n + extra), 0xcd, 16 * (n + extra));
			memset((void *)list.buffer, 0xcd, bytes);
#ifdef VRX_BENCH_SCHEDULING
			uint64_t workers = worker_time(pool);
#endif
			uint64_t cpu   = process_time();
			uint64_t start = SDL_GetTicksNS();
			assert(compile(&frame, &list, &pool->executor, how));
			uint64_t elapsed = SDL_GetTicksNS() - start;
			cpu              = process_time() - cpu;
#ifdef VRX_BENCH_SCHEDULING
			workers = worker_time(pool) - workers;
#endif
			assert(bytes == list.head && staging == list.staging_size);
			assert(!memcmp(copy, list.buffer, bytes) && !memcmp(copy + bytes, backend.ring.mapped_base, staging));
			const vrx_compile_stats_t *t = &list.stats;
			assert(t->instances == baseline.instances && t->emitted_draws == baseline.emitted_draws && t->pipeline_changes == baseline.pipeline_changes && t->buffer_changes == baseline.buffer_changes && t->material_changes == baseline.material_changes && t->sampler_changes == baseline.sampler_changes);
			assert(t->gather_ns + t->partition_ns + t->resolve_ns + t->validate_ns + t->sort_ns + t->batch_ns + t->allocate_ns + t->instance_ns + t->copy_ns + t->emit_ns <= t->compile_ns && t->compile_ns <= elapsed);
			if (trial < 0)
				continue;
			printf("%s,%u,%u,%u,%u,%s,%d,%u,%zu,%" PRIu64 ",%u", names[shape], n, phases, incompatible, pool->executor.workers, strategies[how], trial, t->emitted_draws, bytes, t->peak_bytes, pool->calls);
#ifdef VRX_BENCH_SCHEDULING
			bool parallel_emit = split_emit;
			printf(",%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%d", n + extra, pool->latency_ns, workers, estimate_ns, estimate, split_emit);
#else
			bool parallel_emit = t->emitted_draws >= 2 && (how == FORCED || how == ALL || (how == AUTO && pool->executor.workers >= vrx_parallel_thresholds.emit_workers && t->emitted_draws >= vrx_parallel_thresholds.emit));
#endif
			if (parallel_emit)
				assert(pool->calls >= 2);
			uint64_t scratch  = 2 * n * sizeof(vrx_entry_t) + (phases + 1) * sizeof(uint32_t) + phases * sizeof(vrx_phase_plan_t) + t->emitted_draws * sizeof(vrx_batch_t) + t->emitted_copies * sizeof(vrx_t2cmd_upload_buffer_t);
			uint64_t fields[] = {scratch, pool->startup, pool->dispatch, pool->join, pool->imbalance, pool->longest, t->gather_ns, t->resolve_ns, t->validate_ns, t->partition_ns, t->sort_ns, t->batch_ns, t->allocate_ns, t->instance_ns, t->copy_ns, t->emit_ns, t->compile_ns, elapsed, cpu, t->allocate_ns + t->instance_ns + t->emit_ns, list.capacity, parallel_emit ? pool->previous_call : 0, parallel_emit ? pool->last_call : 0};
			for (unsigned f = 0; f < SDL_arraysize(fields); f++)
				printf(",%" PRIu64, fields[f]);
			putchar('\n');
		}
	}
	free(copy);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void header(void)
{
	puts("scene,input,phases,incompatible,workers,strategy,sample,draws,t2_B,peak_B,calls,"
#ifdef VRX_BENCH_SCHEDULING
	     "instances,delay_ns,workers_ns,estimate_ns,estimate,split,"
#endif
	     "scratch_B,startup_ns,dispatch_ns,join_ns,imbalance_ns,longest_ns,gather_ns,resolve_ns,validate_ns,partition_ns,sort_ns,batch_ns,allocate_ns,instance_ns,copy_ns,emit_ns,compile_ns,cpu_ns,process_ns,assembly_ns,capacity_B,sizing_ns,writing_ns");
}
#ifdef VRX_BENCH_SCHEDULING
int main(void)
{
	header();
	const enum strategy phase[] = {SERIAL, AUTO, ALL};
	if (getenv("VRX_INTEGRATED")) {
		trials = 501;
		for (unsigned i = 0; i < 2; ++i) {
			bool        delayed = i ^ (getenv("REVERSE") != NULL);
			test_pool_t pool    = {.profile = true, .latency_ns = delayed ? 20000 : 0};
			pool_init(&pool, 4);
			measure(&pool, 16384, 4, RANDOM, 0, phase, SDL_arraysize(phase));
			pool_fini(&pool);
		}
		return 0;
	}
	const enum strategy emit[]    = {SERIAL, FRONT, AUTO, FORCED, COMPLEXITY, BYTES};
	const unsigned      sizes[]   = {8192, 10922, 10923, 16383, 16384, 65535, 65536, N};
	const unsigned      streams[] = {4096, 8192, 12288, 16383, 16384, N};
	const unsigned      counts[]  = {2, 4, 8, 4};
	for (unsigned c = 0; c < SDL_arraysize(counts); c++) {
		test_pool_t pool = {.profile = true, .latency_ns = c == 3 ? 20000 : 0};
		pool_init(&pool, counts[c]);
		for (unsigned j = 0; j < SDL_arraysize(sizes); j++) {
			unsigned n = sizes[j];
			if (counts[c] != 4 && n != 16384 && n != N)
				continue;
			trials = n == 16383 || n == 16384 ? 501 : TRIALS;
			measure(&pool, n, 4, RANDOM, 0, phase, SDL_arraysize(phase));
		}
		trials = TRIALS;
		measure(&pool, N, 4, SKEW, 0, phase, SDL_arraysize(phase));
		measure(&pool, 16384, 1, HEAVY, 0, phase, SDL_arraysize(phase));
		for (unsigned j = 0; j < SDL_arraysize(streams); j++) {
			unsigned n = streams[j];
			if (counts[c] == 2 && n != 16384 && n != N)
				continue;
			unsigned modes = counts[c] == 2 ? 4 : SDL_arraysize(emit);
			measure(&pool, n, 1, DISTINCT, 0, emit, modes);
			measure(&pool, n, 16, FRAGMENTED, 0, emit, modes);
		}
		pool_fini(&pool);
	}
	return 0;
}
#else
int main(int argc, char **argv)
{
	assert(argc == 2);
	header();
	for (unsigned workers = 1; workers <= 8; workers *= 2) {
		bool emission = !strcmp(argv[1], "emission");
		if (emission && workers == 1)
			continue;
		bool spread = !strcmp(argv[1], "spread");
		if ((spread || !strcmp(argv[1], "mix")) && workers != 1 && workers != 4)
			continue;
		test_pool_t pool = {.profile = true};
#ifdef VRX_BENCH_NO_COMPILER_TIMERS
		pool.profile = false;
#endif
		pool_init(&pool, workers);
		if (emission) {
			const enum strategy modes[] = {SERIAL, FRONT, FORCED, AUTO};
			const unsigned      sizes[] = {1, 256, 4096, 8192, 16383, 16384, N};
			for (unsigned i = 0; i < SDL_arraysize(sizes); i++)
				measure(&pool, sizes[i], 1, DISTINCT, 0, modes, SDL_arraysize(modes));
			measure(&pool, N, 1, LINEAR, 0, modes, SDL_arraysize(modes));
			measure(&pool, N, 1, MATERIAL, 0, modes, SDL_arraysize(modes));
			measure(&pool, N, 1, DEPTH, 0, modes, SDL_arraysize(modes));
			measure(&pool, N, 4, SPREAD, 10000, modes, SDL_arraysize(modes));
			measure(&pool, N, 16, FRAGMENTED, 0, modes, SDL_arraysize(modes));
		} else if (spread || !strcmp(argv[1], "mix")) {
			const enum strategy modes[]  = {SERIAL, AUTO};
			const unsigned      shares[] = {0, 1, 1000, 5000, 10000, 50000};
			for (unsigned i = 0; i < SDL_arraysize(shares); i++) {
				if (spread) {
					measure(&pool, N, 4, SPREAD, shares[i], modes, 2);
					continue;
				}
				measure(&pool, N, 4, MIX, shares[i], modes, 2);
				measure(&pool, N, 4, CUTS, shares[i], modes, 2);
			}
			if (!spread)
				measure(&pool, N, 5, SEPARATE, 1, modes, 2);
		} else if (!strcmp(argv[1], "scale")) {
			const enum strategy modes[] = {SERIAL, VALIDATE, ORDER, BATCH, FILL, ALL, AUTO};
			measure(&pool, N, 1, RANDOM, 0, modes, 7);
			measure(&pool, N, 4, RANDOM, 0, modes, 7);
			measure(&pool, N, 4, SKEW, 0, modes, 7);
			measure(&pool, N, 4, UNIQUE, N, modes, 7);
			measure(&pool, N, 1, CONSTANT, 0, modes, 7);
		} else {
			assert(!strcmp(argv[1], "sweep"));
			const enum strategy modes[] = {SERIAL, ALL, AUTO};
			const unsigned      sizes[] = {1, 256, 1024, 4096, 8192, 16384, 32768, 65536, 100000};
			for (unsigned i = 0; i < SDL_arraysize(sizes); i++) {
				unsigned n = sizes[i];
				for (unsigned phases = 1; phases <= 16; phases *= 4)
					measure(&pool, n, phases, RANDOM, 0, modes, 3);
				measure(&pool, n, 4, CONSTANT, 0, modes, 3);
			}
		}
		pool_fini(&pool);
	}
	return 0;
}
#endif
