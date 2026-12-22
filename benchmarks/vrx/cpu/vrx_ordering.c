/* Compile the same four worker arenas under independent permutations.
 * Precompute the oracle from logical objects, never from compiler entries. */
#include "test_gpu.h"
#include "../../../vendor/vrx/src/vrx_t2.h"
#include "../../../vendor/vrx/src/backend/internal.h"
#include <SDL3/SDL_timer.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N    = 100000,
	WORKERS = 4,
	TRIALS  = 101 };
typedef enum { ORDERED,
	STRIPED,
	SHUFFLED } distribution_t;
typedef struct {
	uint32_t phase, sequence, pipeline, material, mesh, matrix;
} object_t;
static object_t objects[2][N], expected[2][N];
static uint32_t permutation[N];

static uint32_t mix(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	return x ^ (x >> 16);
}

static int compare(const void *x, const void *y)
{
	const object_t *a = x, *b = y;
	if (a->phase != b->phase)
		return a->phase < b->phase ? -1 : 1;
	if (a->pipeline != b->pipeline)
		return a->pipeline < b->pipeline ? -1 : 1;
	if (a->material != b->material)
		return a->material < b->material ? -1 : 1;
	return (a->sequence > b->sequence) - (a->sequence < b->sequence);
}

/* Read T2, including geometry changes, and expand each physical draw. */
static void replay(const vrx_t2cmd_list_t *list, const object_t *order, bool reference)
{
	uint32_t pipeline = UINT32_MAX, material = UINT32_MAX, vertex = UINT32_MAX, index = UINT32_MAX;
	uint32_t base = 0, seen = 0;
	for (size_t pos = 0; pos < list->head;) {
		const uint8_t *cmd = list->buffer + pos;
		uint32_t       op;
		memcpy(&op, cmd, sizeof(op));
		size_t size = vrx_t2_op_size(op);
		assert(size && size <= list->head - pos);
		pos += size;
		if (op == VRX_T2OP_BIND_PIPELINE || op == VRX_T2OP_BIND_MATERIAL) {
			vrx_t2cmd_bind_handle_t bind;
			memcpy(&bind, cmd, sizeof(bind));
			if (op == VRX_T2OP_BIND_PIPELINE)
				pipeline = bind.handle;
			else
				material = bind.handle;
		} else if (op == VRX_T2OP_BIND_VERTEX_BUFFER || op == VRX_T2OP_BIND_INDEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t bind;
			memcpy(&bind, cmd, sizeof(bind));
			if (op == VRX_T2OP_BIND_VERTEX_BUFFER)
				vertex = bind.slice.byte_offset;
			else
				index = bind.slice.byte_offset;
		} else if (op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET) {
			vrx_t2cmd_instance_index_offset_t push;
			memcpy(&push, cmd, sizeof(push));
			base = push.index;
		} else if (op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t draw;
			memcpy(&draw, cmd, sizeof(draw));
			assert(draw.count == 3 && draw.instance_count && (!reference || draw.instance_count == 1));
			assert(draw.instance_count <= N - seen && base == 4 * N + seen);
			uint32_t phase = order[seen].phase;
			for (uint32_t i = 0; i < draw.instance_count; i++) {
				const object_t       *o = order + seen++;
				vrx_instance_record_t rec;
				memcpy(&rec, list->ring->mapped_base + (base++) * sizeof(rec), sizeof(rec));
				assert(o->phase == phase && o->pipeline == pipeline && o->material == material);
				assert(o->mesh * 60 == vertex && o->mesh * 6 == index);
				assert(rec.byte_offset == 64 * o->matrix && rec.sequence == o->sequence && !rec.local_id && !rec.reserved);
			}
		}
	}
	assert(seen == N && list->stats.instances == N && list->stats.transferred_bytes == 80 * N);
}

static void measure(unsigned phases, bool random, bool sparse, distribution_t spans, bool churn)
{
	for (unsigned version = 0; version < 2; version++) {
		for (unsigned i = 0; i < N; i++) {
			uint32_t rank = i / phases;
			/* Alternate between two populations. Replace 10% and change
			 * the state of a disjoint 10% of surviving objects. */
			if (churn && version && i % 10 == 0)
				rank += N;
			unsigned state = random ? mix(i + 137) & 255 : 0;
			if (churn && version && i % 10 <= 1)
				state ^= 159;
			objects[version][i] = (object_t){i % phases, sparse ? rank * 20011u + 19 : rank,
			state >> 6, state & 63, churn ? state % 8 : 0, i};
		}
		memcpy(expected[version], objects[version], sizeof(objects[version]));
		qsort(expected[version], N, sizeof(object_t), compare);
	}
	vrx_backend_t backend;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){N * 80, 256, 256, N * 80, N + 1});
	vrx_sdlgpu_pipeline_t pipelines[4];
	for (unsigned i = 0; i < SDL_arraysize(pipelines); i++)
		pipelines[i] = vrx_sdlgpu_views(&backend)->pipelines[0];
	vrx_sdlgpu_views(&backend)->pipelines      = pipelines;
	vrx_sdlgpu_views(&backend)->pipeline_count = SDL_arraysize(pipelines);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){WORKERS, N / WORKERS, N / WORKERS * sizeof(vrx_gcmd_indexed_t)}));
	vrx_phase_desc_t policies[4];
	for (unsigned p = 0; p < phases; p++)
		policies[p].order = VRX_PHASE_OPAQUE;
	vrx_pass_desc_t    pass = {.phases = policies, .phase_count = phases};
	vrx_t2cmd_list_t   list = {0};
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 480), 0, 60},
	      .indices               = {test_buffer(&backend, VRX_BUFFER_INDEX, 48), 0, 6},
	      .vertex_stride         = 20,
	      .index_format          = VRX_INDEX_U16,
	      .count                 = 3},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS};
	for (int trial = -2; trial < TRIALS; trial++) {
		unsigned version = churn && (trial & 1);
		assert(vrx_backend_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
		vrx_gring_slice_t matrices;
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, N, {1, 64, 64}}, &matrices));
		memset(matrices.cpu_ptr, 0, N * 64);
		draw.instances           = matrices.destination;
		draw.instance_owner      = matrices.instance_owner;
		draw.instances.byte_size = 64;
		for (unsigned w = 0; w < WORKERS; w++) {
			vrx_encoder_t encoder = vrx_frame_encoder(&frame, w);
			for (unsigned j = 0; j < N / WORKERS; j++) {
				unsigned k = w * (N / WORKERS) + j;
				if (spans == STRIPED)
					k = (j / phases * WORKERS + w) * phases + j % phases;
				if (spans == SHUFFLED)
					k = permutation[k];
				const object_t *o                  = &objects[version][k];
				draw.geometry.vertices.byte_offset = o->mesh * 60;
				draw.geometry.indices.byte_offset  = o->mesh * 6;
				draw.instances.byte_offset         = k * 64;
				assert(vrx_encoder_indexed(encoder, (vrx_draw_t){.sequence = o->sequence, .phase = o->phase, .pipeline = o->pipeline, .material = o->material}, &draw));
			}
		}
		bool     ref   = trial == -2;
		uint64_t start = SDL_GetTicksNS();
		assert(vrx_frame_compile(&frame, &list, ref ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
		uint64_t elapsed = SDL_GetTicksNS() - start;
		replay(&list, expected[version], ref);
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&backend, &list, &checked));
		const vrx_compile_stats_t *t = &list.stats;
		assert(t->gather_ns + t->partition_ns + t->resolve_ns + t->validate_ns + t->sort_ns + t->batch_ns + t->instance_ns + t->allocate_ns + t->copy_ns + t->emit_ns <= t->compile_ns && t->compile_ns <= elapsed);
		if (trial >= 0) {
			const char *names[] = {"ordered", "striped", "shuffled"};
			printf("%u,%s,%s,%s,%d,%u,%zu,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
			phases, churn ? "churn" : random ? "random" :
			                                   "constant",
			sparse ? "sparse" : "dense", names[spans], trial, t->emitted_draws, list.head, t->peak_bytes, t->gather_ns, t->partition_ns, t->resolve_ns, t->validate_ns, t->sort_ns, t->batch_ns, t->instance_ns, t->allocate_ns, t->copy_ns, t->emit_ns, t->compile_ns, elapsed);
		}
		assert(vrx_backend_cancel(&backend));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}
int main(void)
{
	puts("phases,state,ids,spans,sample,draws,t2_B,peak_B,gather_ns,partition_ns,resolve_ns,validate_ns,sort_ns,batch_ns,instance_ns,allocate_ns,copy_ns,emit_ns,compile_ns,serial_ns");
	for (unsigned i = 0; i < N; i++)
		permutation[i] = i;
	for (unsigned i = N - 1; i; i--) {
		unsigned j = mix(i + 49) % (i + 1), saved = permutation[i];
		permutation[i] = permutation[j];
		permutation[j] = saved;
	}
	for (unsigned p = 1; p <= 4; p *= 4)
		for (unsigned random = 0; random < 2; random++)
			for (unsigned sparse = 0; sparse < 2; sparse++)
				for (unsigned spans = ORDERED; spans <= SHUFFLED; spans++)
					measure(p, random, sparse, spans, false);
	measure(1, true, true, SHUFFLED, true);
	return 0;
}
