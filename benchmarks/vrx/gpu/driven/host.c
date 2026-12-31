/* Time the real validator on sealed streams without submission or probes
 * inside its loop. Use two reservations even in the cache-hit control. */
#include "test_gpu.h"
#include "backend/internal.h"
#include "compiler/schedule.h"
#include <inttypes.h>
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <string.h>

typedef enum { MERGED,
	SEPARATE,
	UNIQUE,
	MIXED } Shape;

static void measure(unsigned records, unsigned inputs, unsigned workers, bool logical, bool alternate, Shape shape)
{
	vrx_backend_t b;
	unsigned      bytes = (144 * records + 255) & ~255u;
	test_backend_init_limits(&b, &(vrx_frame_limits_t){bytes + 512, 256, 256, bytes, records + 8});
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){workers, inputs, inputs * 128}));
	test_begin(&b, &frame);
	vrx_gring_slice_t matrices[2];
	for (unsigned i = 0; i < 2; i++) {
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, records, {1, 64, 64}}, matrices + i));
		memset(matrices[i].cpu_ptr, 0, records * 64);
	}
	unsigned           meshes = shape == UNIQUE ? records : shape == MIXED ? records / 5 + 1 :
	                                                                         1;
	unsigned           draws  = shape == SEPARATE ? inputs : meshes;
	vrx_gcmd_indexed_t draw   = {
	  .geometry = {.vertices = {test_buffer(&b, VRX_BUFFER_VERTEX, 60 * meshes), 0, 60}, .vertex_stride = 20, .indices = {test_buffer(&b, VRX_BUFFER_INDEX, 6 * meshes), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3},
	  .flags    = (logical ? VRX_GCMD_INDEXED_LOGICAL_IDS : 0) | (shape == SEPARATE ? 0 : VRX_GCMD_INDEXED_BATCHABLE)};
	unsigned first = 0;
	for (unsigned i = 0; i < inputs; i++) {
		/* The resident grid producer groups its final 8k equal meshes.
		 * Also emit that tail as individual inputs at identical geometry. */
		unsigned mesh                      = shape == UNIQUE ? i : shape == MIXED && i < records / 5 ? i + 1 :
		                                                                                               0;
		draw.geometry.vertices.byte_offset = 60 * mesh;
		draw.geometry.indices.byte_offset  = 6 * mesh;
		draw.instance_count                = i + 1 == inputs ? records - first : 1;
		const vrx_gring_slice_t *m         = matrices + (alternate && (i & 1));
		draw.instances                     = m->destination;
		draw.instance_owner                = m->instance_owner;
		draw.instances.byte_offset += 64 * first;
		draw.instances.byte_size = 64 * draw.instance_count;
		first += draw.instance_count;
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, i / (inputs / workers)), (vrx_draw_t){.sequence = i + 1}, &draw));
	}
	vrx_t2cmd_list_t list = {0};
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(list.stats.instances == records && list.stats.emitted_draws == draws);
	vrx_schedule_t        schedule = {0};
	vrx_validated_frame_t checked;
	assert(!vrx_validate_commands(&b, &list, &checked));
	vrx_upload_plan_t *plan = b.ring.uploads;
	assert(plan->selection_count == inputs && plan->used.owners == 2 && plan->table_count == draws);
	for (unsigned i = 0; i < inputs; ++i)
		assert(plan->selections[i].owner == matrices[alternate && (i & 1)].instance_owner && plan->selections[i].logical == logical);
	const vrx_upload_request_t *table = plan->requests + plan->used.count - 1;
	vrx_instance_record_t      *rows  = (void *)vrx_record_address(&b.ring, table->source_offset);
	vrx_instance_record_t      *last  = rows + table->bytes / sizeof(*rows) - 1;
	vrx_instance_record_t       saved = *last;
	for (unsigned j = 0; j < 4; j++) {
		((uint8_t *)last)[4 * j] ^= 1;
		assert(vrx_validate_commands(&b, &list, &checked));
		*last = saved;
	}
	for (int sample = -2; sample < 31; sample++) {
		vrx_compile_stats_t stats = {0};
		uint64_t            start = SDL_GetTicksNS();
		if (workers > 1) {
			assert(vrx_schedule_gather(&schedule, frame.recording, &stats));
			assert(schedule.count == inputs && stats.t1_bytes == list.stats.t1_bytes);
		} else {
			assert(!vrx_validate_commands(&b, &list, &checked));
		}
		uint64_t elapsed = SDL_GetTicksNS() - start;
		if (sample >= 0)
			printf("%u,%u,%u,%u,%u,%u,%u,%u,%d,%" PRIu64 "\n", records, inputs, workers, logical, alternate, shape,
			(unsigned)((uintptr_t)rows % 4096), (unsigned)((uintptr_t)plan->selections % 4096), sample, elapsed);
	}
	vrx_schedule_free(&schedule);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&b));
}

int main(int argc, char **argv)
{
	bool validation = argc == 2 && !strcmp(argv[1], "--validation");
	assert(argc == 1 || validation);
	printf("records,inputs,workers,logical,alternate,%s,records_mod4096,selections_mod4096,sample,ns\n", validation ? "shape" : "separate");
	for (unsigned id = 0; id < 2; id++) {
		measure(1, 1, 1, id, false, MERGED);
		measure(10000, 1, 1, id, false, MERGED);
		if (validation)
			measure(10000, 2001, 1, id, false, MIXED);
		for (Shape shape = MERGED; shape <= (validation ? MIXED : SEPARATE); shape++)
			for (unsigned misses = 0; misses < 2; misses++)
				measure(10000, 10000, 1, id, misses, shape);
	}
	if (!validation)
		measure(100000, 100000, 4, false, false, MERGED);
}
