/* Compile one sealed recording under alternate execution strategies. */
#include "vrx_pool.h"
#include "../vendor/vrx/src/compiler/plan.h"
#include "../vendor/vrx/src/backend/sdlgpu/internal.h"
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
	UNIQUE } shape_t;
static const char *names[] = {"random", "constant", "skew", "mix", "separate", "cuts", "spread", "unique"};
typedef struct {
	uint32_t phase, interval, material, seq, mesh;
} object_t;
static object_t expected[N];

static int compare(const void *x, const void *y)
{
	const object_t *a = x, *b = y;
	if (a->phase != b->phase)
		return a->phase < b->phase ? -1 : 1;
	if (a->interval != b->interval)
		return a->interval < b->interval ? -1 : 1;
	if (a->material != b->material)
		return a->material < b->material ? -1 : 1;
	return (a->seq > b->seq) - (a->seq < b->seq);
}

/* Check physical bindings, interval cuts and every logical record. */
static void replay(vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list, unsigned n, bool reference)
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
			assert(draw.count == 3 && draw.instance_count && draw.instance_count <= n - seen);
			assert(base == 4 * n + seen && (!reference || draw.instance_count == 1));
			const object_t *first = expected + seen;
			for (unsigned j = 0; j < draw.instance_count; j++) {
				const object_t *o = expected + seen++;
				assert(first->phase == o->phase && first->interval == o->interval);
				assert(o->material == material && vertex == o->mesh * 60);
				vrx_instance_record_t rec;
				memcpy(&rec, list->ring->mapped_base + (base++) * sizeof(rec), sizeof(rec));
				assert(rec.index == o->seq && rec.sequence == o->seq && !rec.local_id && !rec.reserved);
			}
		}
	}
	assert(seen == n);
}

enum strategy { SERIAL,
	VALIDATE,
	ORDER,
	BATCH,
	FILL,
	ALL,
	AUTO };
static const char *strategies[] = {"serial", "validate", "order", "batch", "fill", "all", "auto"};
static bool        compile(vrx_frame_t *frame, vrx_t2cmd_list_t *list, const vrx_executor_t *executor, enum strategy how)
{
	if (how == SERIAL)
		return vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED);
	if (how == AUTO)
		return vrx_frame_compile_parallel(frame, list, VRX_COMPILE_OPTIMIZED, executor);
	vrx_thresholds_t thresholds = {
	how == VALIDATE || how == ALL ? 0 : UINT32_MAX,
	how == ORDER || how == ALL ? 0 : UINT32_MAX,
	how == BATCH || how == ALL ? 0 : UINT32_MAX,
	how == FILL || how == ALL ? 0 : UINT32_MAX};
	return vrx_compile(frame, list, VRX_COMPILE_OPTIMIZED, executor, thresholds);
}

static void measure(test_pool_t *pool, unsigned n, unsigned phases, shape_t shape, unsigned incompatible, const enum strategy *modes, unsigned nmodes)
{
	vrx_t2_sdlgpu_t backend;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){N * 80, 256, 256, N * 80, N + 1});
	vrx_frame_t frame;
	unsigned    per = (n + ARENAS - 1) / ARENAS;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){ARENAS, per, per * sizeof(vrx_gcmd_indexed_t)}));
	vrx_phase_desc_t policies[16];
	for (unsigned p = 0; p < phases; p++)
		policies[p].order = VRX_PHASE_OPAQUE;
	vrx_pass_desc_t pass = {.phases = policies, .phase_count = phases};
	assert(vrx_t2_sdlgpu_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &(vrx_frame_desc_t){&pass, 1}));
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, n, &matrices));
	memset(matrices.cpu_ptr, 0, n * 64);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, N * 60), 0, 60},
	      .indices               = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6},
	      .vertex_stride         = 20,
	      .index_format          = VRX_INDEX_U16,
	      .count                 = 3},
	.transforms     = {matrices.destination.buffer, 0, 64},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
	for (unsigned i = n; i--;) {
		uint32_t phase = i % phases;
		if (shape == SKEW && i < n * 9 / 10)
			phase = 0;
		if (shape == SEPARATE)
			phase = i == 0 ? phases - 1 : i % (phases - 1);
		uint32_t rank     = i / phases;
		uint32_t interval = shape == CUTS ? rank / 6250 : 0;
		uint32_t flags    = interval && !(rank % 6250) ? VRX_BOUNDARY_BEFORE : 0;
		uint32_t mesh     = phase * (n / phases) + rank < incompatible;
		if (shape == UNIQUE)
			mesh = i;
		if (shape == SEPARATE)
			mesh = i == 0;
		/* Permute the ranks within each phase, preserving exact shares. */
		if (shape == SPREAD)
			mesh = (rank * 7919u % (n / phases)) * phases + phase < incompatible;
		uint32_t mat                       = shape == CONSTANT ? 0 : ((i * 2654435761u) ^ (i * 796405u >> 8)) >> 24;
		expected[i]                        = (object_t){phase, interval, mat, i, mesh};
		draw.transforms.byte_offset        = i * 64;
		draw.geometry.vertices.byte_offset = mesh * 60;
		vrx_draw_t meta                    = {.phase = phase, .sequence = i, .material = mat, .flags = flags};
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, i / per), meta, &draw));
	}
	qsort(expected, n, sizeof(*expected), compare);
	vrx_t2cmd_list_t list = {0};
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE));
	replay(&backend, &list, n, true);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	replay(&backend, &list, n, false);
	size_t   bytes = list.head, staging = list.staging_size;
	uint8_t *copy = malloc(bytes + staging);
	assert(copy && staging == 80 * n);
	memcpy(copy, list.buffer, bytes);
	memcpy(copy + bytes, backend.ring.mapped_base, staging);
	for (int trial = -1; trial < TRIALS; trial++) {
		for (unsigned j = 0; j < nmodes; j++) {
			enum strategy how = modes[(trial + 1 + j) % nmodes];
			pool->dispatch = pool->join = pool->imbalance = pool->longest = pool->calls = 0;
			memset(backend.ring.mapped_base + 64 * n, 0xcd, 16 * n);
			uint64_t start = SDL_GetTicksNS();
			assert(compile(&frame, &list, &pool->executor, how));
			uint64_t elapsed = SDL_GetTicksNS() - start;
			assert(bytes == list.head && staging == list.staging_size);
			assert(!memcmp(copy, list.buffer, bytes) && !memcmp(copy + bytes, backend.ring.mapped_base, staging));
			const vrx_compile_stats_t *t = &list.stats;
			assert(t->gather_ns + t->partition_ns + t->resolve_ns + t->validate_ns + t->sort_ns + t->batch_ns + t->allocate_ns + t->instance_ns + t->copy_ns + t->emit_ns <= t->compile_ns && t->compile_ns <= elapsed);
			if (trial < 0)
				continue;
			printf("%s,%u,%u,%u,%u,%s,%d,%u,%zu,%" PRIu64 ",%u", names[shape], n, phases, incompatible, pool->executor.workers, strategies[how], trial, t->emitted_draws, bytes, t->peak_bytes, pool->calls);
			uint64_t scratch  = 2 * n * sizeof(vrx_entry_t) + (phases + 1) * sizeof(uint32_t) + phases * sizeof(vrx_phase_plan_t) + t->emitted_draws * sizeof(vrx_batch_t) + t->emitted_copies * sizeof(vrx_t2cmd_upload_buffer_t);
			uint64_t fields[] = {scratch, pool->startup, pool->dispatch, pool->join, pool->imbalance, pool->longest, t->gather_ns, t->resolve_ns, t->validate_ns, t->partition_ns, t->sort_ns, t->batch_ns, t->allocate_ns, t->instance_ns, t->copy_ns, t->emit_ns, t->compile_ns, elapsed};
			for (unsigned f = 0; f < SDL_arraysize(fields); f++)
				printf(",%" PRIu64, fields[f]);
			putchar('\n');
		}
	}
	free(copy);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	puts("scene,input,phases,incompatible,workers,strategy,sample,draws,t2_B,peak_B,calls,scratch_B,startup_ns,dispatch_ns,join_ns,imbalance_ns,longest_ns,gather_ns,resolve_ns,validate_ns,partition_ns,sort_ns,batch_ns,allocate_ns,instance_ns,copy_ns,emit_ns,compile_ns,cpu_ns");
	for (unsigned workers = 1; workers <= 8; workers *= 2) {
		bool spread = !strcmp(argv[1], "spread");
		if ((spread || !strcmp(argv[1], "mix")) && workers != 1 && workers != 4)
			continue;
		test_pool_t pool = {.profile = true};
		pool_init(&pool, workers);
		if (spread || !strcmp(argv[1], "mix")) {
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
