/* Time the validator on three views of one immutable T1 stream. No sorting,
 * setup, replay, or reconstruction of payloads in the measured interval. */
#include "test_gpu.h"
#include "../../../vendor/vrx/src/compiler/plan.h"
#include "../../../vendor/vrx/src/backend/sdlgpu/internal.h"
#include <SDL3/SDL_timer.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N   = 100000,
	ORDERS = 3 };
static const char *names[] = {"sequential", "random", "material"};

static uint32_t mix(uint32_t x)
{
	x ^= x << 13;
	x ^= x >> 17;
	return x ^ (x << 5);
}

static void measure(bool unique)
{
	vrx_frame_t        frame;
	vrx_t2_sdlgpu_t    backend;
	vrx_t2cmd_list_t   list   = {0};
	vrx_frame_limits_t limits = {N * 80, 256, 256, N * 80, N + 1};
	test_backend_init_limits(&backend, &limits);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, N, N * sizeof(vrx_indexed_packet_t)}));
	vrx_phase_desc_t phase = {VRX_PHASE_OPAQUE};
	vrx_pass_desc_t  pass  = {.phases = &phase, .phase_count = 1};
	assert(vrx_t2_sdlgpu_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &(vrx_frame_desc_t){&pass, 1}));
	vrx_encoder_t     worker = vrx_frame_encoder(&frame, 0);
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, N, &matrices));
	memset(matrices.cpu_ptr, 0, N * 64);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, N * 60), 0, 60},
	      .indices               = {test_buffer(&backend, VRX_BUFFER_INDEX, N * 6), 0, 6},
	      .vertex_stride         = 20,
	      .index_format          = VRX_INDEX_U16,
	      .count                 = 3},
	.transforms     = {matrices.destination.buffer, 0, 64},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE};
	for (uint32_t i = N; i--;) {
		draw.transforms.byte_offset        = i * 64;
		draw.geometry.vertices.byte_offset = unique ? i * 60 : 0;
		draw.geometry.indices.byte_offset  = unique ? i * 6 : 0;
		vrx_draw_t meta                    = {.sequence = i, .material = (mix(i + 0x12345678u) >> 8) & 255};
		assert(vrx_encoder_indexed(worker, meta, &draw));
	}
	vrx_entry_t *views[ORDERS];
	for (int i = 0; i < ORDERS; i++) {
		views[i] = calloc(N, sizeof(vrx_entry_t));
		assert(views[i]);
	}
	/* Check expanded output independently for both modes before sampling. */
	for (int mode = VRX_COMPILE_REFERENCE; mode >= 0; --mode) {
		assert(vrx_frame_compile(&frame, &list, mode));
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&backend, &list, &checked));
		assert(list.stats.emitted_draws == (mode == VRX_COMPILE_REFERENCE || unique ? N : 256));
		const vrx_instance_record_t *records = (const void *)(backend.ring.mapped_base + N * 64);
		for (uint32_t i = 0; i < N; i++) {
			vrx_entry_t entry = list.workspace->phases[0].entries[i];
			uint32_t    id    = entry.packet->sequence;
			assert(id < N && records[i].index == id);
			if (i) {
				const vrx_packet_t *prev = views[2][i - 1].packet;
				assert(prev->material < entry.packet->material || (prev->material == entry.packet->material && prev->sequence < id));
			}
			views[2][i]          = entry;
			views[0][N - 1 - id] = entry;
		}
	}
	uint32_t seed = 1234567;
	memcpy(views[1], views[0], N * sizeof(vrx_entry_t));
	for (uint32_t i = N - 1; i > 0; --i) {
		seed             = mix(seed);
		uint32_t    j    = seed % (i + 1);
		vrx_entry_t temp = views[1][i];
		views[1][i]      = views[1][j];
		views[1][j]      = temp;
	}
	vrx_snapshot_t snapshot;
	vrx_registry_resolve(backend.resources, &snapshot);
	for (int trial = -1; trial < 101; trial++) {
		for (int j = 0; j < ORDERS; j++) {
			int              k = (trial + ORDERS + j) % ORDERS;
			bool             shared_indexed;
			uint64_t         start      = SDL_GetTicksNS();
			vrx_validation_t validation = vrx_validation(&snapshot, &backend.transforms);
			assert(vrx_validate_packets(views[k], N, &validation, &shared_indexed));
			uint64_t ns = SDL_GetTicksNS() - start;
			assert(shared_indexed == !unique);
			if (trial >= 0)
				printf("%s,%s,%d,%u,%" PRIu64 ",%" PRIu64 "\n", unique ? "unique" : "shared", names[k], trial, N, ns, list.stats.peak_bytes);
		}
	}
	for (int i = 0; i < ORDERS; i++)
		free(views[i]);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}
int main(void)
{
	puts("geometry,order,sample,input,validate_ns,peak_B");
	measure(false);
	measure(true);
	return 0;
}
