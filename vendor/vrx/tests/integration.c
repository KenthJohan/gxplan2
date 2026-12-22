#include "submission.h"
#include "../src/compiler/plan.h"
#include "../src/backend/internal.h"
#include <pthread.h>
#include <string.h>

/* Two views extract independent subsets of a single published tick. The
 * second view must run between the first view's two strict groups. */
enum { FIRST = 100000,
	SECOND   = 3,
	RESUME   = 7,
	DEAD     = 10 };
typedef struct {
	vrx_geometry_t    mesh;
	vrx_gring_slice_t matrices;
	unsigned          visible[2];
} publication_t;

typedef struct {
	const publication_t *published;
	vrx_encoder_t        encoder;
	vrx_logical_draw_t  *draws;
	unsigned             view;
} reader_t;

static void *extract(void *arg)
{
	const reader_t      *reader = arg;
	const publication_t *tick   = reader->published;
	unsigned             n      = 0;
	for (unsigned i = 0; i < 4; ++i) {
		if (!(tick->visible[reader->view] & (1u << i)))
			continue;
		vrx_buffer_slice_t matrix = tick->matrices.destination;
		matrix.byte_offset += i * 64;
		matrix.byte_size   = 64;
		reader->draws[n++] = (vrx_logical_draw_t){
		.geometry = tick->mesh, .vertices = 1, .indices = 2, .instances = matrix, .instance_stride = 64, .instance_version = 3, .sequence = 10 * (i + 1), .instance_count = 1, .flags = i == 3 ? VRX_BOUNDARY_BEFORE : 0, .indexed_flags = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
	}
	assert(n == (reader->view ? 2u : 3u));
	while (n) {
		const vrx_logical_draw_t *d    = reader->draws + --n;
		vrx_work_id_t             work = reader->view ? SECOND : (n == 2 ? RESUME : FIRST);
		vrx_draw_t                meta = {.work = work, .sequence = d->sequence, .depth = d->sequence, .flags = d->flags};
		vrx_gcmd_indexed_t        cmd  = {d->geometry, d->instances, 1, d->indexed_flags, tick->matrices.instance_owner};
		assert(vrx_encoder_indexed(reader->encoder, meta, &cmd));
	}
	return NULL;
}

static bool reverse(void *user, uint32_t count, vrx_compile_job_t job, void *context)
{
	++*(unsigned *)user;
	while (count)
		if (!job(context, --count))
			return false;
	return true;
}

static void check_order(const vrx_t2cmd_list_t *list, bool optimized)
{
	const uint32_t expected[] = {0, 1, 2, 1, 3};
	unsigned       tables = optimized ? 3 : 5, seen = 0;
	assert(list->stats.input_draws == 6 && list->stats.emitted_draws == tables && list->stats.instances == 5);
	assert(list->stats.batches == (optimized ? 2u : 0u));
	for (unsigned i = 0; i < tables; ++i) {
		vrx_version_t v;
		assert(vrx_upload_version(list, list->ring->uploads->producers.count + i, 11, &v) && v.origin == VRX_GENERATED_WRITE);
		const vrx_instance_record_t *records = (const void *)(list->ring->mapped_base + v.write.source);
		unsigned                     n       = optimized && i < 2 ? 2 : 1;
		assert(v.extent.buffer.byte_size == n * sizeof(*records));
		for (unsigned j = 0; j < n; ++j) {
			uint32_t matrix = expected[seen++];
			assert(records[j].byte_offset == matrix * 64 && records[j].sequence == (matrix + 1) * 10 && !records[j].local_id);
		}
	}
	assert(seen == 5);
	unsigned passes = 0;
	for (size_t cursor = 0; cursor < list->head;) {
		uint32_t op;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_graph_pass_t graph;
			memcpy(&graph, list->buffer + cursor, sizeof(graph));
			assert(passes < 3 && graph.work == ((vrx_work_id_t[]){FIRST, SECOND, RESUME})[passes]);
			vrx_t2cmd_render_pass_t pass;
			memcpy(&pass, list->buffer + cursor, sizeof(pass));
			assert(pass.color.load == (passes ? VRX_LOAD : VRX_CLEAR) && pass.color.store == VRX_STORE);
			if (!passes)
				assert(pass.color.clear[2] == 1);
			++passes;
		}
		assert(vrx_t2_op_size(op));
		cursor += vrx_t2_op_size(op);
	}
	assert(passes == 3);
}

/* RESUME owns a valid record that FIRST did not select. */
static void substituted_index(vrx_backend_t *b, vrx_t2cmd_list_t *list)
{
	vrx_version_t first;
	assert(vrx_upload_version(list, list->ring->uploads->producers.count, 11, &first));
	vrx_instance_record_t *record = (void *)(list->ring->mapped_base + first.write.source);
	assert(record->byte_offset == 0 && record->sequence == 10);
	vrx_validated_frame_t checked;
	/* Byte 256 is either unowned or the first record of another array
	 * with the same layout. Neither may replace FIRST's record zero. */
	record->byte_offset = 4 * 64;
	assert(!vrx_backend_submit(b, list) && gpu.mapped);
	record->byte_offset = 3 * 64;
	assert(!vrx_backend_submit(b, list) && gpu.mapped);
	record->byte_offset         = 0;
	vrx_instance_record_t saved = record[0];
	record[0]                   = record[1];
	record[1]                   = saved;
	assert(!vrx_backend_submit(b, list) && gpu.mapped);
	record[1] = record[0];
	record[0] = saved;
	record->sequence++;
	assert(!vrx_backend_submit(b, list) && gpu.mapped);
	record[0] = saved;
	record->local_id++;
	assert(!vrx_backend_submit(b, list) && gpu.mapped);
	record[0] = saved;
	assert(!vrx_validate_commands(b, list, &checked) && gpu.mapped);
}

static void views(bool adjacent)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 5, 640}));
	vrx_t2cmd_list_t    ref = {0}, opt = {0}, parallel = {0};
	vrx_buffer_handle_t vertices = test_buffer(&b, VRX_BUFFER_VERTEX, 60), indices = test_buffer(&b, VRX_BUFFER_INDEX, 6);
	vrx_buffer_handle_t unused     = test_buffer(&b, VRX_BUFFER_VERTEX, 60);
	vrx_texture_view_t  target     = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_region_t        color      = {.kind = VRX_TEXTURE_RANGE, .texture = target};
	vrx_version_t       versions[] = {
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {vertices, 0, 60}}},
    {.id = 2, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {indices, 0, 6}}},
    {0}, {.id = 4, .extent = color}, {.id = 5, .extent = color}, {.id = 6, .extent = color}, {.id = 7, .extent = color},
    {.id = 8, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {unused, 0, 60}}}};
	vrx_logical_draw_t a[3], other[2], dead;
	vrx_attachment_t   attachments[] = {
    {.view = target, .load = VRX_LOAD, .input = 5, .output = 6},
    {.view = target, .output = 7, .clear = {1, 0, 0, 1}},
    {.view = target, .output = 4, .clear = {0, 0, 1, 1}},
    {.view = target, .load = VRX_LOAD, .input = 4, .output = 5}};
	vrx_work_t work[] = {
	{.id = RESUME, .render = &(vrx_render_group_t){attachments, 1, a + 2, 1}},
	{.id = DEAD, .render = &(vrx_render_group_t){attachments + 1, 1, &dead, 1}},
	{.id = FIRST, .render = &(vrx_render_group_t){attachments + 2, 1, a, 2}},
	{.id = SECOND, .render = &(vrx_render_group_t){attachments + 3, 1, other, 2}}};
	vrx_logical_phase_t phases[] = {
	{501, VRX_PHASE_BACK_TO_FRONT, (vrx_work_id_t[]){SECOND}, 1},
	{UINT32_MAX, VRX_PHASE_STRICT, (vrx_work_id_t[]){FIRST, DEAD, RESUME}, 3}};
	vrx_logical_pass_t passes[] = {{62, phases, 1}, {90000, phases + 1, 1}};
	vrx_logical_desc_t desc     = {.versions = versions, .version_count = 8, .work = work, .work_count = 4, .passes = passes, .pass_count = 2, .roots = &(vrx_root_t){VRX_ROOT_PRESENT, 6}, .root_count = 1};
	assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.ring, &desc));
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}}, &matrices));
	memset(matrices.cpu_ptr, 0, 256);
	publication_t tick      = {.mesh = {.vertices = {vertices, 0, 60}, .indices = {indices, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3},
	     .matrices                   = matrices,
	     .visible                    = {0xb, 0x6}};
	reader_t      readers[] = {{&tick, vrx_frame_encoder(&frame, 0), a, 0}, {&tick, vrx_frame_encoder(&frame, 1), other, 1}};
	pthread_t     workers[2];
	for (unsigned i = 0; i < 2; ++i)
		assert(!pthread_create(&workers[i], NULL, extract, readers + i));
	for (unsigned i = 0; i < 2; ++i)
		assert(!pthread_join(workers[i], NULL));
	memset(&tick, 0, sizeof(tick));
	dead                          = a[0];
	dead.sequence                 = 30;
	dead.vertices                 = 8;
	dead.geometry.vertices.buffer = unused;
	vrx_gcmd_indexed_t hidden     = {dead.geometry, dead.instances, 1, dead.indexed_flags, matrices.instance_owner};
	assert(vrx_encoder_indexed(readers[1].encoder, (vrx_draw_t){.work = DEAD, .sequence = 30}, &hidden));
	assert(vrx_frame_producer_version(&frame, matrices.request, 3, versions + 2));
	if (adjacent) {
		vrx_gring_slice_t second;
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &second));
		assert(second.destination.byte_offset == 256 && second.instance_owner != matrices.instance_owner);
		memset(second.cpu_ptr, 0, 64);
		unsigned calls = 0;
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_compile(&frame, &parallel, mode, &(vrx_executor_t){4, &calls, reverse}, (vrx_thresholds_t){0}));
			check_order(&parallel, mode == VRX_COMPILE_OPTIMIZED);
			substituted_index(&b, &parallel);
		}
		assert(calls && vrx_backend_cancel(&b));
		vrx_t2cmd_list_free(&parallel);
		vrx_frame_fini(&frame);
		assert(vrx_backend_fini(&b));
		return;
	}
	assert(!versions[2].write.revision && !vrx_frame_producer_version(&frame, 1, 3, versions + 2));
	assert(vrx_buffer_release(b.resources, unused) && vrx_buffer_release(b.resources, vertices) && vrx_buffer_release(b.resources, indices));
	assert(vrx_frame_compile(&frame, &ref, VRX_COMPILE_REFERENCE));
	check_order(&ref, false);
	substituted_index(&b, &ref);
	vrx_version_t generated;
	assert(vrx_upload_version(&ref, 1, 10, &generated));
	assert(!vrx_frame_producer_version(&frame, 1, 10, &generated));
	vrx_logical_desc_t prior    = {.versions = &generated, .version_count = 1};
	vrx_logical_t     *snapshot = vrx_logical_build(&prior);
	assert(snapshot && !vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrices));
	assert(vrx_frame_compile(&frame, &opt, VRX_COMPILE_OPTIMIZED));
	check_order(&opt, true);
	substituted_index(&b, &opt);
	assert(!vrx_graph_build(snapshot) && !vrx_logical_build(&prior));
	vrx_logical_free(snapshot);
	assert(!vrx_backend_submit(&b, &ref) && gpu.mapped);
	unsigned calls = 0;
	assert(vrx_compile(&frame, &parallel, VRX_COMPILE_OPTIMIZED, &(vrx_executor_t){4, &calls, reverse}, (vrx_thresholds_t){0}));
	assert(calls == 6 && parallel.head == opt.head && !memcmp(opt.buffer, parallel.buffer, opt.head));
	check_order(&parallel, true);
	substituted_index(&b, &parallel);
	/* Both later passes load and store one draw. Swapping their identities
	 * must fail before replay even though their attachments agree. */
	for (size_t cursor = 0; cursor < parallel.head;) {
		uint32_t op;
		uint8_t *bytes = (uint8_t *)parallel.buffer + cursor;
		memcpy(&op, bytes, sizeof(op));
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_graph_pass_t pass;
			memcpy(&pass, bytes, sizeof(pass));
			if (pass.work == SECOND || pass.work == RESUME) {
				pass.work = pass.work == SECOND ? RESUME : SECOND;
				memcpy(bytes, &pass, sizeof(pass));
			}
		}
		cursor += vrx_t2_op_size(op);
	}
	assert(!vrx_backend_submit(&b, &parallel) && gpu.mapped);
	assert(vrx_frame_compile(&frame, &ref, VRX_COMPILE_REFERENCE));
	check_order(&ref, false);
	assert(!gpu.released && vrx_backend_submit(&b, &ref));
	assert(gpu.released == 1 && gpu.buffers[5].released && draws == 5);
	assert(!vrx_logical_build(&desc) && !vrx_frame_producer_version(&frame, 0, 3, versions + 2));
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&b, &frame);
		assert(vrx_frame_compile(&frame, &ref, VRX_COMPILE_REFERENCE) && vrx_backend_submit(&b, &ref));
		assert(gpu.released == 1);
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&b) && gpu.released == 1);
	gpu.fail_wait = false;
	assert(vrx_backend_begin(&b) && gpu.released == 3 && vrx_backend_cancel(&b));
	vrx_t2cmd_list_free(&ref);
	vrx_t2cmd_list_free(&opt);
	vrx_t2cmd_list_free(&parallel);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&b));
}

/* Each variant starts a fresh generation so an invalid declaration
 * cannot be repaired behind the compiler's sealed snapshot. */
static void declarations(void)
{
	enum { COUNT,
		SLOT,
		VIEW,
		RANGE,
		EFFECT,
		CUT,
		MATRIX,
		BATCH,
		IMPORT,
		EXPIRED,
		LOAD,
		UNSUPPORTED,
		MISSING,
		CULLED,
		VALID };
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 2, 256}));
	vrx_t2cmd_list_t             list     = {0};
	vrx_texture_view_t           color    = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_texture_view_t           sample   = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	SDL_GPUTextureSamplerBinding pair     = {(SDL_GPUTexture *)&gpu, (SDL_GPUSampler *)&gpu};
	vrx_sdlgpu_material_t        material = {&pair, 1, &sample};
	vrx_sdlgpu_views(&b)->materials       = &material;
	vrx_sdlgpu_views(&b)->material_count  = 1;
	vrx_version_t old                     = {0};
	for (unsigned test = COUNT; test <= VALID; ++test) {
		vrx_logical_draw_t  d     = {.sequence = 5, .instance_count = 1, .vertices = 1, .indices = 2, .instance_stride = 64, .instance_version = 3, .material = {&sample, 1}, .samples = &(vrx_version_id_t){4}, .indexed_flags = VRX_GCMD_INDEXED_BATCHABLE};
		vrx_attachment_t    a     = {.view = color, .output = 5};
		vrx_render_group_t  group = {&a, 1, &d, 1};
		vrx_work_t          work  = {.id = UINT32_MAX, .name = "test", .render = &group, .observable = test == LOAD};
		vrx_logical_phase_t phase = {12, VRX_PHASE_OPAQUE, &work.id, 1};
		vrx_version_t       v[6]  = {0};
		v[3]                      = (vrx_version_t){.id = 4, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = sample}};
		v[4]                      = (vrx_version_t){.id = 5, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}};
		v[5]                      = (vrx_version_t){.id = 6, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}};
		vrx_logical_desc_t desc   = {.versions = v, .version_count = 6, .work = &work, .work_count = 1, .passes = &(vrx_logical_pass_t){100, &phase, 1}, .pass_count = 1};
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, &desc));
		vrx_gring_slice_t vertex, index, matrix;
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 64, 4}}, &vertex));
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 2}}, &index));
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &matrix));
		memset(vertex.cpu_ptr, 0, 64);
		memset(index.cpu_ptr, 0, 6);
		memset(matrix.cpu_ptr, 0, 128);
		d.geometry             = (vrx_geometry_t){.vertices = vertex.destination, .indices = index.destination, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3};
		d.instances            = matrix.destination;
		d.instances.byte_size  = 64;
		vrx_gcmd_indexed_t cmd = {d.geometry, d.instances, 1, d.indexed_flags, matrix.instance_owner};
		vrx_encoder_t      e   = vrx_frame_encoder(&f, 0);
		assert(!vrx_encoder_indexed(e, (vrx_draw_t){0}, &cmd));
		assert(!vrx_encoder_indexed(e, (vrx_draw_t){.work = 17}, &cmd));
		assert(!vrx_encoder_indexed(e, (vrx_draw_t){.work = work.id, .pass = 1}, &cmd));
		if (test != MISSING)
			assert(vrx_encoder_indexed(e, (vrx_draw_t){.work = work.id, .sequence = 5, .flags = test == EFFECT || test == VALID ? VRX_SIDE_EFFECT : 0}, &cmd));
		assert(vrx_frame_producer_version(&f, vertex.request, 1, v));
		assert(vrx_frame_producer_version(&f, index.request, 2, v + 1) && v[1].write.initialized_bytes == 8);
		assert(vrx_frame_producer_version(&f, matrix.request, 3, v + 2));
		vrx_texture_view_t other = sample;
		switch (test) {
		case COUNT:
			++d.instance_count;
			d.instances.byte_size += 64; /* Keep the declaration valid while disagreeing with T1. */
			break;
		case SLOT:
			++d.slots.pipeline;
			break;
		case VIEW:
			other.texture       = vrx_texture_identity();
			v[3].extent.texture = other;
			d.material.views    = &other;
			break;
		case RANGE:
			d.geometry.vertices.byte_size = 60;
			break;
		case EFFECT:
			break; /* Unreported side effect on a dead branch. */
		case CUT:
			d.flags = VRX_BOUNDARY_BEFORE;
			break;
		case MATRIX:
			d.instances.byte_offset += 64;
			break;
		case BATCH:
			d.indexed_flags = 0;
			break;
		case IMPORT:
			v[0].origin = VRX_IMPORTED_INITIALIZED;
			v[0].write  = (vrx_frame_write_t){0};
			break;
		case EXPIRED:
			v[0] = old;
			break;
		case LOAD:
			a.load  = VRX_LOAD;
			a.input = 6;
			break;
		case UNSUPPORTED:
			work.observable   = true;
			work.requirements = VRX_REQUIRE_INDIRECT;
			break;
		case MISSING:
		case CULLED:
			break;
		case VALID:
			d.flags         = VRX_SIDE_EFFECT;
			work.observable = true;
			break;
		}
		if (test == BATCH)
			old = v[0];
		if (test == CULLED) {
			vrx_t2cmd_list_t empty = {0};
			assert(vrx_frame_compile(&f, &empty, VRX_COMPILE_REFERENCE));
			assert(!empty.head && !empty.buffer && !empty.stats.emitted_copies && empty.stats.requested_copies == 3);
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED));
			assert(!vrx_backend_submit(&b, &empty) && gpu.mapped);
			assert(!list.head && !list.stats.transferred_bytes && vrx_backend_submit(&b, &list));
			assert(!gpu.mapped && !vrx_logical_build(&desc));
			vrx_t2cmd_list_free(&empty);
			continue;
		} else if (test == VALID) {
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED));
			assert(list.stats.emitted_draws == 1 && !list.stats.batches);
			list.head = 0;
			assert(!vrx_backend_submit(&b, &list) && gpu.mapped);
		} else {
			assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED) && !list.head && *vrx_logical_error());
			assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_REFERENCE) && !list.head && gpu.mapped);
			assert(!vrx_encoder_indexed(e, (vrx_draw_t){.work = work.id}, &cmd));
		}
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

/* Matching proves sequence uniqueness before liveness, even if the
 * entire phase would disappear. Check both dense and sparse collisions. */
static void duplicate_dead(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 4, 640}));
	vrx_t2cmd_list_t    list   = {0};
	vrx_buffer_handle_t src    = test_buffer(&b, VRX_BUFFER_VERTEX, 60);
	vrx_geometry_t      mesh   = {.vertices = {src, 0, 60}, .vertex_stride = 20, .count = 3};
	vrx_texture_view_t  target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_version_t       v[]    = {{.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = mesh.vertices}},
	         {.id = 2, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = target}}};
	vrx_logical_draw_t  d[4];
	vrx_attachment_t    a      = {.view = target, .output = 2};
	vrx_render_group_t  render = {&a, 1, d, 4};
	vrx_work_t          w      = {.id = 5, .name = "unused", .render = &render};
	vrx_logical_phase_t phase  = {1, VRX_PHASE_STRICT, &w.id, 1};
	vrx_logical_desc_t  desc   = {.versions = v, .version_count = 2, .work = &w, .work_count = 1, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = 1};
	for (unsigned stride = 1; stride <= 37; stride += 36) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, &desc));
		for (unsigned i = 0; i < 4; i++) {
			d[i]            = (vrx_logical_draw_t){.vertices = 1, .geometry = mesh, .sequence = stride * i, .instance_count = 1};
			vrx_draw_t meta = {.work = w.id, .sequence = stride * ((unsigned[]){3, 1, 0, 1})[i]};
			assert(vrx_encoder_array(vrx_frame_encoder(&f, 0), meta, &(vrx_gcmd_array_t){.geometry = mesh, .instance_count = 1}));
		}
		for (unsigned mode = 0; mode < 2; mode++) {
			assert(!vrx_frame_compile(&f, &list, mode) && !list.head);
			assert(!strcmp(vrx_logical_error(), "conflicting phase sequence [unused #5]"));
		}
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	duplicate_dead();
	views(false);
	declarations();
	views(true);
}
