#include "passes.h"
#include "submission.h"
#include "lifetimes.h"
#include "../src/rendering/recording/declarations.h"
#include "../src/rendering/compiler/plan.h"
#include "../src/rendering/backend/internal.h"
#include <pthread.h>
#include <string.h>

/* Two views extract independent subsets of a single published tick. The
 * second view must run between the first view's two strict groups. */
enum { FIRST = 100000,
	SECOND   = 3,
	RESUME   = 7,
	DEAD     = 10 };
typedef struct {
	vrx_encoder_t encoder;
	unsigned      view, visible;
} reader_t;

static void *extract(void *arg)
{
	const reader_t *reader = arg;
	vrx_encoder_t   e      = reader->encoder;
	if (reader->view) {
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = SECOND, .color = {.load = VRX_LOAD, .input = 4, .output = 5}}));
		void *matrices = vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}});
		assert(matrices);
		memset(matrices, 0, 256);
	} else {
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = RESUME, .color = {.load = VRX_LOAD, .input = 5, .output = 6}}));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = FIRST, .color = {.output = 4, .clear = {0, 0, 1, 1}}}));
	}
	for (int i = 3; i >= 0; i--) {
		if (!(reader->visible & (1u << i)))
			continue;
		uint32_t seq = 10 * (i + 1);
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
		                                 .id             = reader->view ? SECOND : i == 3 ? RESUME :
		                                                                                    FIRST,
		                                 .bindings       = {.sequence = seq, .depth = seq, .flags = i == 3 ? VRX_BOUNDARY_BEFORE : 0},
		                                 .mesh           = {1, 2},
		                                 .instances      = 3,
		                                 .instance_range = {i, 1},
		                                 .flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE}));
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
	assert(list->stats.declared_groups == 4 && list->stats.live_groups == 3);
	assert(list->stats.input_draws == 6 && list->stats.emitted_draws == tables && list->stats.instances == 5);
	vrx_upload_stats_t uploads = list->stats.uploads;
	assert(uploads.reservations == list->ring->uploads->producers.count);
	assert(uploads.entry_bytes == 256 + 64 * (uploads.reservations - 1));
	assert(uploads.tables == tables && uploads.table_bytes == 5 * 16);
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
	unsigned passes = 0, groups = 0;
	for (size_t cursor = 0; cursor < list->head;) {
		uint32_t op;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_render_pass_t pass;
			memcpy(&pass, list->buffer + cursor, sizeof(pass));
			assert(pass.color.load == (passes ? VRX_LOAD : VRX_CLEAR) && pass.color.store == VRX_STORE);
			if (!passes)
				assert(pass.color.clear[2] == 1);
			++passes;
		}
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS || op == VRX_T2OP_NEXT_GRAPH_GROUP) {
			uint32_t work;
			memcpy(&work, list->buffer + cursor + group_id_offset(op), sizeof(work));
			assert(groups < 3 && work == ((vrx_work_id_t[]){FIRST, SECOND, RESUME})[groups]);
			++groups;
		}
		assert(vrx_t2_op_size(op));
		cursor += vrx_t2_op_size(op);
	}
	assert(groups == 3 && passes == (MERGE_PASSES ? 1u : 3u));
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

static void view_lifetimes(const vrx_frame_t *frame)
{
	vrx_logical_t *l = vrx_expand_recording(frame->recording->joined);
	assert(l);
	vrx_graph_t *g = vrx_graph_build(l);
	check_views(g);
	vrx_graph_free(g);
	vrx_logical_free(l);
}

static void views(bool adjacent)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 5, 640}));
	vrx_t2cmd_list_t    ref = {0}, opt = {0}, parallel = {0};
	vrx_buffer_handle_t vertices = test_buffer(&b, VRX_BUFFER_VERTEX, 60), indices = test_buffer(&b, VRX_BUFFER_INDEX, 6);
	vrx_buffer_handle_t unused = test_buffer(&b, VRX_BUFFER_VERTEX, 60);
	vrx_texture_view_t  target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.ring, target));
	vrx_encoder_t             e        = vrx_frame_encoder(&frame, 0);
	const vrx_logical_phase_t phases[] = {
	{501, VRX_PHASE_BACK_TO_FRONT, (vrx_work_id_t[]){SECOND}, 1},
	{UINT32_MAX, VRX_PHASE_STRICT, (vrx_work_id_t[]){FIRST, DEAD, RESUME}, 3}};
	assert(vrx_graph_pass(e, (vrx_logical_pass_t){62, phases, 1}));
	assert(vrx_graph_pass(e, (vrx_logical_pass_t){90000, phases + 1, 1}));
	assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 6));
	reader_t  readers[] = {{e, 0, 0xb}, {vrx_frame_encoder(&frame, 1), 1, 0x6}};
	pthread_t workers[2];
	for (unsigned i = 0; i < 2; ++i)
		assert(!pthread_create(&workers[i], NULL, extract, readers + (i ^ adjacent)));
	for (unsigned i = 0; i < 2; ++i)
		assert(!pthread_join(workers[i], NULL));
	assert(vrx_graph_mesh(e, (vrx_mesh_t){1, 2}, &(vrx_geometry_t){.vertices = {vertices, 0, 60}, .indices = {indices, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3}));
	assert(vrx_graph_vertices(e, 8, &(vrx_vertex_range_t){.buffer = unused, .stride = 20, .count = 3, .origin = VRX_IMPORTED_INITIALIZED}));
	assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = DEAD, .bindings.sequence = 30, .mesh = {8, 2}, .instances = 3, .instance_range.count = 1, .color = {.output = 7, .clear = {1, 0, 0, 1}}}));
	if (adjacent) {
		vrx_gring_slice_t second;
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &second));
		assert(second.destination.byte_offset == 256 && second.instance_owner == 2);
		memset(second.cpu_ptr, 0, 64);
		unsigned calls = 0;
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_compile(&frame, &parallel, mode, &(vrx_executor_t){4, &calls, reverse}, (vrx_thresholds_t){0}));
			check_order(&parallel, mode == VRX_COMPILE_OPTIMIZED);
			substituted_index(&b, &parallel);
		}
		assert(calls && vrx_backend_cancel(&b));
		vrx_t2cmd_list_fini(&parallel);
		vrx_frame_fini(&frame);
		assert(vrx_backend_fini(&b));
		return;
	}
	assert(vrx_buffer_release(b.resources, unused) && vrx_buffer_release(b.resources, vertices) && vrx_buffer_release(b.resources, indices));
	assert(vrx_frame_compile(&frame, &ref, VRX_COMPILE_REFERENCE, NULL));
	check_order(&ref, false);
	view_lifetimes(&frame);
	substituted_index(&b, &ref);
	vrx_version_t generated;
	assert(vrx_upload_version(&ref, 1, 10, &generated));
	assert(!vrx_graph_alloc(e, 10, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 4, 4}}));
	vrx_logical_desc_t prior    = {.versions = &generated, .version_count = 1};
	vrx_logical_t     *snapshot = vrx_logical_build(&prior);
	assert(snapshot && !vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}));
	assert(vrx_frame_compile(&frame, &opt, VRX_COMPILE_OPTIMIZED, NULL));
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
	/* Both later groups load and store one draw. Swapping their identities
	 * must fail before replay even though their attachments agree. */
	for (size_t cursor = 0; cursor < parallel.head;) {
		uint32_t op;
		uint8_t *bytes = (uint8_t *)parallel.buffer + cursor;
		memcpy(&op, bytes, sizeof(op));
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS || op == VRX_T2OP_NEXT_GRAPH_GROUP) {
			uint32_t work;
			uint8_t *id = bytes + group_id_offset(op);
			memcpy(&work, id, sizeof(work));
			if (work == SECOND || work == RESUME) {
				work = work == SECOND ? RESUME : SECOND;
				memcpy(id, &work, sizeof(work));
			}
		}
		cursor += vrx_t2_op_size(op);
	}
	assert(!vrx_backend_submit(&b, &parallel) && gpu.mapped);
	assert(vrx_frame_compile(&frame, &ref, VRX_COMPILE_REFERENCE, NULL));
	check_order(&ref, false);
	assert(!gpu.released && vrx_backend_submit(&b, &ref));
	assert(gpu.released == 1 && gpu.buffers[5].released && draws == 5);
	assert(!vrx_graph_root(e, VRX_ROOT_PRESENT, 6));
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&b, &frame);
		assert(vrx_frame_compile(&frame, &ref, VRX_COMPILE_REFERENCE, NULL) && vrx_backend_submit(&b, &ref));
		assert(gpu.released == 1);
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&b) && gpu.released == 1);
	gpu.fail_wait = false;
	assert(vrx_backend_begin(&b) && gpu.released == 3 && vrx_backend_cancel(&b));
	vrx_t2cmd_list_fini(&ref);
	vrx_t2cmd_list_fini(&opt);
	vrx_t2cmd_list_fini(&parallel);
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
		DUPLICATE,
		IMPORT,
		EXPIRED,
		LOAD,
		UNKNOWN,
		MISSING,
		ARG_EXTENT,
		ARG_ALIGNMENT,
		ARG_IMPORT,
		ARG_USAGE,
		ARG_PARTIAL,
		ARG_COPY,
		CULLED,
		VALID };
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){2, 2, 256}));
	vrx_t2cmd_list_t             list     = {0};
	vrx_texture_view_t           color    = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_texture_view_t           sample   = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	SDL_GPUTextureSamplerBinding pair     = {(SDL_GPUTexture *)&gpu, (SDL_GPUSampler *)&gpu};
	vrx_sdlgpu_material_t        material = {&pair, 1, &sample};
	vrx_sdlgpu_views(&b)->materials       = &material;
	vrx_sdlgpu_views(&b)->material_count  = 1;
	vrx_encoder_t       old               = {0};
	vrx_buffer_handle_t imported          = test_buffer(&b, VRX_BUFFER_INDIRECT, 24);
	vrx_buffer_handle_t storage           = test_buffer(&b, VRX_BUFFER_STORAGE, 24);
	for (unsigned test = COUNT; test <= VALID; ++test) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, color));
		vrx_encoder_t       e = vrx_frame_encoder(&f, 0), other = vrx_frame_encoder(&f, 1);
		vrx_version_id_t    texture = 4;
		vrx_graph_indexed_t draw    = {.id = UINT32_MAX, .mesh = {1, 2}, .instances = 3, .instance_range.count = 1, .bindings = {.sequence = 5, .vertex_stride = 20, .samples = &texture, .sample_count = 1}, .flags = VRX_GCMD_INDEXED_BATCHABLE};
		if (test == COUNT)
			draw.instance_range.count = 3;
		if (test == SLOT)
			draw.bindings.slots.pipeline = UINT16_MAX;
		if (test == RANGE)
			draw.vertex_range.first = 4;
		if (test == MATRIX)
			draw.instance_range.first = 2;
		if (test == EFFECT || test == VALID)
			draw.bindings.flags = VRX_SIDE_EFFECT;
		if (test == UNKNOWN)
			draw.id = 17;
		if (test >= ARG_EXTENT && test <= ARG_COPY) {
			draw.argument_offset = 4;
			assert(!vrx_graph_draw_indexed(e, &draw)); /* An offset needs a version. */
			draw.arguments = 7;
			assert(!vrx_graph_draw_indexed(e, &draw)); /* Cannot batch an explicit command. */
			draw.flags = 0;
			if (test == ARG_IMPORT) {
				assert(vrx_graph_buffer(other, 7, (vrx_buffer_slice_t){imported, 0, 24}, VRX_IMPORTED_INITIALIZED));
			} else {
				bool  copy = test >= ARG_USAGE;
				void *args = vrx_graph_alloc(other, copy ? 8 : 7, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 6, {0, 4, 4}});
				assert(args);
				memset(args, 0, 24);
				if (test == ARG_EXTENT)
					draw.argument_offset = UINT32_MAX - 3;
				if (test == ARG_ALIGNMENT)
					draw.argument_offset = 2;
				if (copy) {
					vrx_buffer_handle_t dst  = test == ARG_USAGE ? storage : imported;
					uint32_t            size = test == ARG_PARTIAL ? 16 : 20;
					memcpy(args, &(vrx_indexed_arguments_t){3, 1, 0, 0, 0}, 20);
					assert(vrx_graph_buffer(other, 7, (vrx_buffer_slice_t){dst, 0, 24}, VRX_PRODUCED));
					assert(vrx_graph_copy(other, &(vrx_graph_copy_t){.id = 2, .source = 8, .destination = 7, .read = {0, size}, .write = {4, size}}));
				}
			}
		}
		assert(vrx_graph_draw_indexed(e, &draw));
		texture                   = 0; // The sample ID was copied, including on a dead branch.
		vrx_graph_render_t render = {.id = UINT32_MAX, .name = "test", .color.output = 5, .observable = test == VALID || test == LOAD || test == ARG_COPY};
		if (test == LOAD)
			render.color = (vrx_graph_color_t){.load = VRX_LOAD, .input = 6, .output = 5};
		assert(vrx_graph_render(other, &render));
		if (test == DUPLICATE)
			assert(vrx_graph_render(e, &render));
		if (test == CUT) {
			draw.bindings.flags = VRX_BOUNDARY_BEFORE;
			draw.bindings.sequence++;
			texture = 4;
			assert(vrx_graph_draw_indexed(other, &draw));
		}
		if (test == EXPIRED)
			assert(!vrx_graph_alloc(old, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 64, {0, 1, 4}}));
		old = e;
		if (test != EXPIRED) {
			void *vertex = vrx_graph_alloc(other, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 64, {0, 1, 4}});
			assert(vertex);
			memset(vertex, 0, 64);
		}
		void *index  = vrx_graph_alloc(other, 2, &(vrx_allocation_t){VRX_ALLOC_INDEX, 3, {0, 2, 2}});
		void *matrix = vrx_graph_alloc(other, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}});
		assert(index && matrix);
		memset(index, 0, 6);
		memset(matrix, 0, 128);
		if (test == IMPORT)
			assert(vrx_graph_replace(e, 3, 1));
		if (test != MISSING) {
			vrx_texture_view_t view = sample;
			if (test == VIEW)
				view.texture = vrx_texture_identity();
			assert(vrx_graph_texture(e, 4, view));
		}
		if (test == LOAD)
			assert(vrx_graph_texture(other, 6, color));
		if (test == CULLED) {
			vrx_t2cmd_list_t empty = {0};
			assert(vrx_frame_compile(&f, &empty, VRX_COMPILE_REFERENCE, NULL));
			assert(empty.stats.declared_groups == 1 && !empty.stats.live_groups);
			assert(!empty.head && !empty.buffer && !empty.stats.emitted_copies && empty.stats.requested_copies == 3);
			vrx_upload_stats_t uploads = empty.stats.uploads;
			assert(uploads.reservations == 3 && uploads.useful_bytes == 198 && uploads.occupied_bytes == 256);
			assert(!uploads.entry_bytes && !uploads.tables && !uploads.table_bytes);
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL));
			assert(!vrx_backend_submit(&b, &empty) && gpu.mapped);
			assert(!list.head && !list.stats.transferred_bytes && vrx_backend_submit(&b, &list));
			assert(!gpu.mapped && b.outcome == VRX_FRAME_EMPTY && list.stats.declared_groups == 1 && !list.stats.live_groups);
			vrx_t2cmd_list_fini(&empty);
			continue;
		} else if (test == ARG_COPY) {
			/* The second worker supplies a copy at a different offset. */
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL));
			vrx_logical_t *l = vrx_expand_recording(f.recording->joined);
			assert(l);
			const vrx_work_group_t *group = l->groups + vrx_work_index(l, draw.id);
			assert(group->requirements == VRX_REQUIRE_INDIRECT);
			vrx_logical_free(l);
			vrx_validated_frame_t checked;
			assert(!vrx_validate_commands(&b, &list, &checked) && gpu.mapped);
		} else if (test == VALID) {
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL));
			assert(list.stats.emitted_draws == 1 && !list.stats.batches);
			list.head = 0;
			assert(!vrx_backend_submit(&b, &list) && gpu.mapped);
		} else {
			assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL) && !list.head && *vrx_logical_error());
			assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_REFERENCE, NULL) && !list.head && gpu.mapped);
			assert(!vrx_graph_draw_indexed(e, &draw));
			if (test == DUPLICATE)
				assert(strstr(vrx_logical_error(), "#4294967295"));
			if (test == IMPORT)
				assert(strstr(vrx_logical_error(), "version 3"));
		}
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

/* Ordering proves sequence uniqueness before liveness, even if the
 * entire phase would disappear. Check both dense and sparse collisions. */
static void duplicate_dead(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 4, 640}));
	vrx_t2cmd_list_t    list   = {0};
	vrx_buffer_handle_t src    = test_buffer(&b, VRX_BUFFER_VERTEX, 60);
	vrx_texture_view_t  target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	for (unsigned stride = 1; stride <= 37; stride += 36) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, target));
		vrx_encoder_t e = vrx_frame_encoder(&f, 0);
		assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = src, .count = 3, .stride = 20, .origin = VRX_IMPORTED_INITIALIZED}));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 5, .color.output = 2, .name = "unused"}));
		for (unsigned i = 0; i < 4; i++)
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 5, .vertices = 1, .bindings = {.slots.pipeline = TEST_ARRAY_PIPELINE, .sequence = stride * ((unsigned[]){3, 1, 0, 1})[i]}}));
		for (unsigned mode = 0; mode < 2; mode++) {
			assert(!vrx_frame_compile(&f, &list, mode, NULL) && !list.head);
			assert(!list.stats.declared_groups && !list.stats.live_groups);
			assert(!strcmp(vrx_logical_error(), "conflicting phase sequence [unused #5]"));
		}
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_fini(&list);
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
