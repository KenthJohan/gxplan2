#include <pthread.h>

static bool unexpected_dispatch(void *user, uint32_t count, vrx_compile_job_t job, void *context)
{
	(void)user;
	(void)count;
	(void)job;
	(void)context;
	CHECK(false);
	return false;
}

/* Cancel, switch formats and reuse the exact same frame, workers, graph
 * declarations and list. A stale encoder must fail even for today's format. */
static void check_choice(const Case *c, Path path, vrx_execution_plan_t *plan)
{
	vrx_backend_t b;
	test_backend_init(&b, ARENA);
	b.max_instances_per_draw = DRAW_CAPACITY;
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){3, REF_OPS, 1024}));
	vrx_t2cmd_list_t list   = {0};
	vrx_encoder_t    stale  = {0};
	Device           device = {test_buffer(&b, VRX_BUFFER_VERTEX, MESHES * TRIANGLE), test_buffer(&b, VRX_BUFFER_INDEX, 6), {0}, FIRST};
	vrx_geometry_t   mesh   = {.vertices = {device.vertices, 0, TRIANGLE}, .indices = {device.indices, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3};
	for (unsigned i = 0; i < 4; ++i) {
		bool runs = i % 2;
		CHECK(vrx_backend_begin(&b));
		vrx_frame_desc_t desc = {&(vrx_pass_desc_t){.phases = &(vrx_phase_desc_t){0}, .phase_count = 1}, 1};
		CHECK(!vrx_begin_recording(&frame, b.resources, &b.ring, (vrx_recording_desc_t){.passes = &desc, .format = (vrx_format_t)2}));
		CHECK(record(c, path, INTERLEAVED, &b, &frame, device, plan, runs));
		vrx_gring_slice_t a = {.destination = {b.ring.uploads->buffers[VRX_FRAME_STORAGE], 0, STRIDE}, .instance_owner = 1};
		for (unsigned w = 0; w < 3; ++w)
			reject_draw(vrx_frame_encoder(&frame, w), path, runs, mesh, &a);
		if (i)
			reject_draw(stale, path, !runs, mesh, &a);
		stale = vrx_frame_encoder(&frame, 2);
		if (runs) {
			vrx_executor_t pool = {.workers = i, .dispatch = unexpected_dispatch};
			CHECK(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, &pool));
			CHECK(!list.head && b.ring.uploads->state == VRX_SEALED);
			CHECK(!vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE, NULL));
			CHECK(!list.head && b.ring.uploads->state == VRX_SEALED);
			reject_draw(stale, path, false, mesh, &a);
		}
		vrx_validated_frame_t checked;
		CHECK(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
		CHECK(!vrx_validate_commands(&b, &list, &checked));
		CHECK(list.stats.input_draws == (runs ? 2 : 3) && list.stats.emitted_draws == 2);
		CHECK(b.ring.uploads->selection_count == c->n);
		uint64_t revision = list.plan_revision;
		reject_draw(stale, path, !runs, mesh, &a);
		if (runs) {
			/* A failed recompile must also invalidate the previous T2. */
			CHECK(!vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE, NULL));
			CHECK(!list.head && !list.plan_revision && b.ring.uploads->state == VRX_SEALED);
		}
		CHECK(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
		CHECK(list.plan_revision > revision && !vrx_validate_commands(&b, &list, &checked));
		CHECK(vrx_backend_cancel(&b));
		reject_draw(stale, path, !runs, mesh, &a);
		CHECK(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL) && !list.head);
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	CHECK(vrx_backend_fini(&b));
}

typedef struct {
	vrx_encoder_t      e;
	vrx_gcmd_indexed_t cmd;
	unsigned           lane;
	bool               runs, accepted;
} Writer;

static void *write_lane(void *arg)
{
	Writer    *w    = arg;
	vrx_draw_t meta = {.sequence = w->lane};
	Member     m    = {w->lane, w->lane, 1};
	if (w->runs)
		w->accepted = vrx_encoder_run(w->e, meta, &w->cmd, (RunInput){&m, 1, false});
	else {
		w->cmd.instances.byte_offset += STRIDE * w->lane;
		w->cmd.instances.byte_size = STRIDE;
		w->accepted                = vrx_encoder_indexed(w->e, meta, &w->cmd);
	}
	return NULL;
}

/* Make the incompatible producer first, middle and last. Retry only
 * its rejected lane after join and check the exact expanded selections. */
static void check_workers(void)
{
	vrx_backend_t b;
	test_backend_init(&b, ARENA);
	b.max_instances_per_draw = DRAW_CAPACITY;
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){3, 1, 88}));
	vrx_t2cmd_list_t list = {0};
	vrx_geometry_t   mesh = {.vertices = {test_buffer(&b, VRX_BUFFER_VERTEX, TRIANGLE), 0, TRIANGLE},
	  .indices                         = {test_buffer(&b, VRX_BUFFER_INDEX, 6), 0, 6},
	  .vertex_stride                   = 20,
	  .index_format                    = VRX_INDEX_U16,
	  .count                           = 3};
	vrx_frame_desc_t desc = {&(vrx_pass_desc_t){.phases = &(vrx_phase_desc_t){0}, .phase_count = 1}, 1};
	for (unsigned i = 0; i < 6; ++i) {
		bool     runs = i % 2;
		unsigned bad  = i % 3;
		CHECK(vrx_backend_begin(&b));
		CHECK(vrx_begin_recording(&frame, b.resources, &b.ring, (vrx_recording_desc_t){.format = runs ? VRX_RUNS : VRX_PACKETS, .passes = &desc}));
		vrx_gring_slice_t a;
		CHECK(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 3, {1, STRIDE, STRIDE}}, &a));
		memset(a.cpu_ptr, 0, STRIDE * 3);
		vrx_gcmd_indexed_t cmd = {.geometry = mesh, .instances = a.destination, .instance_owner = a.instance_owner, .instance_count = 1, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
		Writer             lanes[3];
		pthread_t          jobs[3];
		for (unsigned j = 0; j < 3; ++j) {
			lanes[j] = (Writer){vrx_frame_encoder(&frame, j), cmd, j, runs != (j == bad), false};
			CHECK(!pthread_create(&jobs[j], NULL, write_lane, lanes + j));
		}
		for (unsigned j = 0; j < 3; ++j) {
			CHECK(!pthread_join(jobs[j], NULL));
			CHECK(lanes[j].accepted == (j != bad));
		}
		Writer *retry = lanes + bad;
		CHECK(!retry->e.worker->count && !retry->e.worker->bytes);
		retry->cmd  = cmd;
		retry->runs = runs;
		write_lane(retry);
		CHECK(retry->accepted);
		vrx_validated_frame_t checked;
		CHECK(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
		CHECK(!vrx_validate_commands(&b, &list, &checked));
		CHECK(b.ring.uploads->selection_count == 3 && list.stats.emitted_draws == 2);
		for (unsigned j = 0; j < 3; ++j) {
			vrx_selection_t sel = b.ring.uploads->selections[j];
			CHECK(sel.sequence == j && sel.first == a.destination.byte_offset + j * STRIDE && sel.count == 1);
		}
		CHECK(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	CHECK(vrx_backend_fini(&b));
}
