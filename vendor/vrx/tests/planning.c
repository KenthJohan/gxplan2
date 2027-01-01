#include "pool.h"
#include "plan_inputs.h"
#include "test_gpu.h"
#include "../src/rendering/compiler/plan.h"
#include "../src/rendering/backend/internal.h"
#include <string.h>
#include <stdlib.h>

enum failure { SUCCESS,
	ALLOCATION,
	EMISSION };

static void planned(enum failure failure)
{
	test_pool_t pool = {.delay = true};
	pool_init(&pool, 5);
	vrx_backend_t      backend;
	vrx_frame_limits_t limits = {2560, 256, 256, 2048, failure == ALLOCATION ? 7 : 32};
	test_backend_init_limits(&backend, &limits);
	backend.max_instances_per_draw = 3;
	/* Missing final material fails emission after all tables and copies exist. */
	if (failure == EMISSION)
		vrx_sdlgpu_views(&backend)->material_count = 1;
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 16, 2048}));
	vrx_t2cmd_list_t a = {0}, b = {0};
	vrx_phase_desc_t phases[5] = {0};
	vrx_pass_desc_t  pass      = {.phases = phases, .phase_count = 5};
	assert(vrx_backend_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
	vrx_encoder_t     e = vrx_frame_encoder(&frame, 0);
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 5, {1, 64, 64}}, &matrices));
	memset(matrices.cpu_ptr, 0, 320);
	/* Reserve vertices after matrices so optimized freeze must permute. */
	vrx_gring_slice_t vertices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 24, 4}}, &vertices));
	memset(vertices.cpu_ptr, 1, 24);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = vertices.destination, .vertex_stride = 4, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3},
	.instance_owner = matrices.instance_owner,
	.instances      = matrices.destination,
	.instance_count = 3,
	.flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
	/* Reverse two inputs so the phase must actually use its radix scratch. */
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.sequence = 20}, &draw));
	draw.instance_count = 2;
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.sequence = 10}, &draw));
	draw.instance_count = 1;
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.sequence = 30, .flags = VRX_SIDE_EFFECT}, &draw));
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.sequence = 40}, &draw));
	draw.instance_count = 5;
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.phase = 1, .sequence = UINT32_MAX}, &draw));
	vrx_gcmd_array_t array = {.geometry = {.vertices = draw.geometry.vertices, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_array(e, (vrx_draw_t){.pipeline = TEST_ARRAY_PIPELINE, .phase = 3, .sequence = i}, &array));
	draw.instance_count = 1;
	draw.flags          = VRX_GCMD_INDEXED_BATCHABLE;
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_indexed(e, (vrx_draw_t){.phase = 4, .sequence = 1 - i}, &draw));
	draw.flags |= VRX_GCMD_INDEXED_LOGICAL_IDS;
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.phase = 4, .sequence = 77, .material = failure == EMISSION}, &draw));

	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &a, mode, NULL) == (failure == SUCCESS));
		if (failure != SUCCESS)
			assert(!a.head && backend.ring.uploads->used.count == 2 && !backend.ring.uploads->selection_count);
		uint8_t bytes[2048];
		memcpy(bytes, backend.ring.mapped_base, a.staging_size);
		if (failure == SUCCESS)
			memset(backend.ring.mapped_base + 832, 0xcd, a.staging_size - 832);
		assert(vrx_compile(&frame, &b, mode, &pool.executor, (vrx_thresholds_t){0}) == (failure == SUCCESS));
		if (failure != SUCCESS) {
			assert(backend.ring.uploads->state == VRX_SEALED && !backend.ring.uploads->ordered);
			assert(backend.ring.uploads->revision == (failure == EMISSION ? 2u * ((unsigned)mode + 1) : 0u));
			assert(!b.head && !b.stats.input_draws && backend.ring.uploads->used.count == 2 && !backend.ring.uploads->selection_count);
			assert(backend.ring.uploads->used.staging == 512 + 320 && backend.ring.uploads->used.destination[VRX_FRAME_STORAGE] == 320);
			assert(!vrx_encoder_indexed(e, (vrx_draw_t){0}, &draw));
			continue;
		}
		assert(a.head == b.head && !memcmp(a.buffer, b.buffer, a.head));
		assert(a.staging_size == b.staging_size && !memcmp(bytes, backend.ring.mapped_base, a.staging_size));
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&backend, &b, &checked));
		/* Eight indexed packets survive both combining and splitting.
		 * Record ten starts the second draw of the five-instance packet. */
		assert(backend.ring.uploads->selection_count == 8);
		vrx_instance_record_t *rows = (void *)vrx_record_address(&backend.ring, 832);
		assert(rows[10].local_id == 3 && rows[10].byte_offset == 192);
		vrx_instance_record_t saved = rows[10];
		rows[10]                    = rows[7];
		assert(vrx_validate_commands(&backend, &b, &checked));
		rows[10] = saved;
		assert(!vrx_validate_commands(&backend, &b, &checked));
		assert(b.stats.instances == 17 && b.stats.batches == (mode == VRX_COMPILE_REFERENCE ? 0u : 2u));
		assert(b.stats.pipeline_changes == 4 && b.stats.material_changes == 4 && b.stats.buffer_changes == 13);
		const uint32_t sequences[] = {10, 10, 20, 20, 20, 30, 40, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, 0, 0, 77};
		const unsigned ids[]       = {0, 1, 0, 1, 2, 0, 0, 0, 1, 2, 3, 4, 0, 0, 0};
		const unsigned runs[] = {3, 2, 1, 1, 3, 2, 2, 1}, direct[] = {2, 3, 1, 1, 3, 2, 1, 1, 1};
		unsigned       seen = 0, indexed = 0, arrays = 0, pushes = 0;
		for (size_t pos = 0; pos < b.head;) {
			const uint8_t *cmd = b.buffer + pos;
			uint32_t       op;
			memcpy(&op, cmd, sizeof(op));
			if (op == VRX_T2OP_PUSH_MODEL_MATRIX)
				++pushes;
			if (op == VRX_T2OP_DRAW_ARRAY) {
				assert(seen == 12);
				++arrays;
			}
			if (op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET || op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
				vrx_t2cmd_instance_index_offset_t base;
				memcpy(&base, cmd, sizeof(base));
				assert(base.index == 20 + seen);
				assert((op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) == (seen == 12 || seen == 13));
			}
			if (op == VRX_T2OP_DRAW_INDEXED) {
				vrx_t2cmd_draw_t d;
				memcpy(&d, cmd, sizeof(d));
				assert(indexed < (mode == VRX_COMPILE_REFERENCE ? 9u : 8u));
				assert(d.instance_count == (mode == VRX_COMPILE_REFERENCE ? direct[indexed] : runs[indexed]));
				++indexed;
				for (unsigned j = 0; j < d.instance_count; ++j) {
					assert(seen < 15);
					vrx_instance_record_t rec;
					memcpy(&rec, bytes + 512 + 320 + seen * sizeof(rec), sizeof(rec));
					assert(rec.byte_offset == 64 * ids[seen] && rec.sequence == sequences[seen] && rec.local_id == ids[seen] && !rec.reserved);
					++seen;
				}
			}
			pos += vrx_t2_op_size(op);
		}
		assert(seen == 15 && arrays == 2 && pushes == 1);
	}
	pool_fini(&pool);
	vrx_t2cmd_list_fini(&a);
	vrx_t2cmd_list_fini(&b);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static vrx_execution_plan_t *split_plan(const vrx_logical_phase_t *phase)
{
	const vrx_version_t     versions[] = {plan_buffer(1, 1, 12, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 6, VRX_IMPORTED_INITIALIZED),
	    plan_buffer(3, 3, 320, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED), plan_image(5, 4, VRX_PRODUCED),
	    plan_image(6, 4, VRX_PRODUCED), plan_image(7, 4, VRX_PRODUCED)};
	const vrx_plan_buffer_t rules[]    = {{1, {0, 4, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {1, 64, 64}, 0}};
	const vrx_access_t      inputs[]   = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(2, VRX_ACCESS_INDEX), plan_read(3, VRX_ACCESS_STORAGE)};
	vrx_attachment_t        colors[4];
	vrx_render_group_t      render[4];
	vrx_work_t              work[4];
	for (unsigned i = 0; i < 4; i++) {
		colors[i] = plan_color(i ? 3 + i : 0, 4 + i);
		memset(colors[i].clear, 0, sizeof(colors[i].clear));
		render[i] = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		work[i]   = (vrx_work_t){.id = phase->groups[i], .render = render + i, .accesses = inputs, .access_count = i == 1 ? 0 : i == 2 ? 1 :
		                                                                                                                                 3};
	}
	const vrx_logical_pass_t pass = {1, phase, 1};
	const vrx_root_t         root = {VRX_ROOT_EXPORT, 7};
	const vrx_root_set_t     set  = {&root, 1};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = 7, .buffers = rules, .buffer_count = 3, .work = work, .work_count = 4, .passes = &pass, .pass_count = 1, .choices = &set, .choice_count = 1});
}

/* One input split over two draws, an empty load, an array draw, then two
 * inputs that can share a draw. Only the indexed packets advance the ends. */
static void group_selections(bool reuse)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	b.max_instances_per_draw = 2;
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 512}));
	vrx_geometry_t        mesh     = {.vertices = {test_buffer(&b, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3};
	vrx_buffer_slice_t    indices  = {test_buffer(&b, VRX_BUFFER_INDEX, 6), 0, 6};
	vrx_texture_view_t    color    = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_work_id_t         ids[]    = {4, 3, 2, 1};
	vrx_logical_phase_t   phase    = {1, VRX_PHASE_STRICT, ids, 4};
	vrx_execution_plan_t *compiled = reuse ? split_plan(&phase) : NULL;
	assert(vrx_backend_begin(&b));
	assert(reuse ? vrx_frame_begin_plan(&frame, b.resources, &b.ring, compiled, 0, color) : vrx_frame_begin_graph(&frame, b.resources, &b.ring, color));
	vrx_plan_release(compiled);
	vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
	if (!reuse) {
		assert(vrx_graph_pass(e, (vrx_logical_pass_t){1, &phase, 1}));
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 7));
		for (unsigned i = 0; i < 4; i++)
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = ids[i], .color = {.load = i ? VRX_LOAD : VRX_CLEAR, .input = i ? 3 + i : 0, .output = 4 + i}}));
	}
	void *matrices = vrx_graph_alloc(e, 3, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 5, {1, 64, 64}});
	assert(matrices);
	memset(matrices, 0, 320);
	mesh.indices      = indices;
	mesh.index_format = VRX_INDEX_U16;
	assert(vrx_graph_mesh(e, (vrx_mesh_t){1, 2}, &mesh));
	assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = ids[2], .bindings = {.sequence = 1, .slots.pipeline = TEST_ARRAY_PIPELINE}, .vertices = 1}));
	for (unsigned i = 0; i < 3; i++) {
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = ids[i ? 3 : 0], .bindings.sequence = i ? i + 1 : 0, .mesh = {1, 2}, .instances = 3, .instance_range = {i ? i + 2 : 0, i ? 1 : 3}, .flags = VRX_GCMD_INDEXED_BATCHABLE}));
	}
	vrx_t2cmd_list_t list = {0}, serial = {0};
	test_pool_t      pool = {.delay = true};
	pool_init(&pool, 4);
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &serial, mode, NULL));
		uint8_t expected[80];
		memcpy(expected, b.ring.mapped_base + 320, sizeof(expected));
		pool.calls = 0;
		assert(vrx_compile(&frame, &list, mode, &pool.executor, (vrx_thresholds_t){0}));
		assert(pool.calls == 6 && serial.head == list.head && !memcmp(serial.buffer, list.buffer, list.head));
		assert(!memcmp(expected, b.ring.mapped_base + 320, sizeof(expected)));
		vrx_upload_plan_t *plan = b.ring.uploads;
		assert(plan->operation_count == 4 && plan->selection_count == 3);
		assert(list.stats.batches == (mode == VRX_COMPILE_OPTIMIZED));
		const unsigned draws[] = {2, 0, 1, mode == VRX_COMPILE_REFERENCE ? 2 : 1};
		for (unsigned i = 0; i < 4; ++i) {
			const vrx_scheduled_render_t *render = &plan->operations[i].render;
			assert(render->work == ids[i] && render->draws == draws[i]);
			assert(render->selection_end == (i == 3 ? 3u : 1u));
		}
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&b, &list, &checked));
		/* Place the same five consecutive records in inputs of 2+2+1
		 * instead of 3+1+1. The first group still completes one input,
		 * but has consumed half of the next. All addresses remain exact. */
		vrx_selection_t *s = plan->selections;
		s[0].count--;
		s[1].first -= 64;
		s[1].count++;
		assert(!vrx_backend_submit(&b, &list) && gpu.mapped);
		s[0].count++;
		s[1].first += 64;
		s[1].count--;
		assert(!vrx_validate_commands(&b, &list, &checked));
	}
	assert(vrx_backend_cancel(&b));
	pool_fini(&pool);
	vrx_t2cmd_list_fini(&serial);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&b));
}

/* Keep the 6G.3B instance distribution but put the largest draw one
 * over the device limit. Failure must join the pool and discard all tables. */
static void reject_large_indivisible(void)
{
	enum { packets = 16384,
		instances  = 100000,
		largest    = instances - packets + 1 };
	vrx_backend_t backend;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){instances * 80, 256, 256, instances * 80, packets + 1});
	backend.max_instances_per_draw = largest - 1;
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, packets, packets * sizeof(vrx_gcmd_indexed_t)}));
	test_begin(&backend, &frame);
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, instances, {1, 64, 64}}, &matrices));
	memset(matrices.cpu_ptr, 0, instances * sizeof(float[16]));
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3},
	.instance_owner = matrices.instance_owner,
	.instances      = matrices.destination,
	.flags          = VRX_GCMD_INDEXED_LOGICAL_IDS};
	for (unsigned i = 0; i < packets; i++) {
		draw.instance_count      = i ? 1 : largest;
		draw.instances.byte_size = draw.instance_count * sizeof(float[16]);
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = i}, &draw));
		draw.instances.byte_offset += draw.instances.byte_size;
	}
	test_pool_t pool = {.delay = true};
	pool_init(&pool, 4);
	vrx_t2cmd_list_t list = {0};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; mode++) {
		assert(!vrx_frame_compile(&frame, &list, mode, &pool.executor));
		assert(pool.calls && !list.head && backend.ring.uploads->used.count == 1);
		pool.calls = 0;
	}
	pool_fini(&pool);
	assert(vrx_backend_cancel(&backend));
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void reject_indivisible(void)
{
	vrx_backend_t backend;
	test_backend_init(&backend, 512);
	backend.max_instances_per_draw = 1;
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 256}));
	vrx_t2cmd_list_t   list = {0};
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3},
	.instance_count = 2};
	for (unsigned i = 0; i < 3; ++i) {
		test_begin(&backend, &frame);
		vrx_gring_slice_t matrices;
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &matrices));
		draw.instances      = matrices.destination;
		draw.instance_owner = matrices.instance_owner;
		draw.flags          = i ? VRX_GCMD_INDEXED_BATCHABLE : 0;
		vrx_draw_t meta     = {.flags = i == 1 ? VRX_SIDE_EFFECT : 0};
		if (i == 2) {
			vrx_gcmd_array_t array = {.geometry = {.vertices = draw.geometry.vertices, .vertex_stride = 4, .count = 3}, .instance_count = 2};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &array));
		} else
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), meta, &draw));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode)
			assert(!vrx_frame_compile(&frame, &list, mode, NULL) && !list.head && backend.ring.uploads->used.count == 1);
		assert(vrx_backend_cancel(&backend));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void reject_missing_pairs(void)
{
	vrx_backend_t backend;
	test_backend_init(&backend, 256);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 256}));
	vrx_t2cmd_list_t             list          = {0};
	SDL_GPUTextureSamplerBinding bindings[]    = {{(SDL_GPUTexture *)&gpu, (SDL_GPUSampler *)&gpu}, {(SDL_GPUTexture *)&frame, (SDL_GPUSampler *)&gpu}};
	vrx_sdlgpu_material_t        materials[]   = {{bindings, 1, NULL}, {bindings + 1, 1, NULL}};
	vrx_sdlgpu_views(&backend)->materials      = materials;
	vrx_sdlgpu_views(&backend)->material_count = 2;
	test_begin(&backend, &frame);
	vrx_gcmd_array_t array = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pipeline = TEST_ARRAY_PIPELINE, .sequence = i, .material = i}, &array));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	size_t last = 0;
	for (size_t pos = 0; pos < list.head;) {
		uint32_t op;
		memcpy(&op, list.buffer + pos, sizeof(op));
		if (op == VRX_T2OP_BIND_SAMPLERS)
			last = pos;
		pos += vrx_t2_op_size(op);
	}
	assert(last && list.stats.sampler_changes == 2);
	vrx_t2cmd_samplers_t invalid = {VRX_T2OP_BIND_SAMPLERS, 1, UINT32_MAX, 1};
	uint8_t             *bytes   = (uint8_t *)list.buffer + last;
	memcpy(bytes, &invalid, sizeof(invalid));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	invalid.first    = 0;
	invalid.material = 0;
	memcpy(bytes, &invalid, sizeof(invalid));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	list.head -= sizeof(invalid);
	memmove(bytes, bytes + sizeof(invalid), list.head - last);
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

enum input_case { DIFFERENT_MESH,
	UNTYPED,
	OVERRUN,
	DUPLICATE,
	TABLE_LIMIT };

/* Each arena is locally uniform. Adjacent logical IDs alternate geometry
 * across arenas, so a reduction must compare the actual descriptors. */
static void worker_boundaries(enum input_case which)
{
	enum { WORKERS = 4,
		PER        = 40 };
	test_pool_t pool = {.delay = true};
	pool_init(&pool, WORKERS);
	vrx_backend_t backend;
	uint32_t      capacity = which == TABLE_LIMIT ? 1024 : 4096;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){capacity, 256, 256, capacity, 256});
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){WORKERS, PER, PER * sizeof(vrx_gcmd_indexed_t)}));
	vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_STRICT}};
	vrx_pass_desc_t  pass     = {.phases = phases, .phase_count = 2};
	assert(vrx_backend_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
	vrx_gring_slice_t matrices, hole, tail;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &matrices));
	if (which == UNTYPED)
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 64, 64}}, &hole));
	else
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &hole));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &tail));
	memset(matrices.cpu_ptr, 1, 128);
	memset(hole.cpu_ptr, 2, 64);
	memset(tail.cpu_ptr, 3, 128);
	vrx_buffer_handle_t vertices = test_buffer(&backend, VRX_BUFFER_VERTEX, 120);
	vrx_buffer_handle_t indices  = test_buffer(&backend, VRX_BUFFER_INDEX, 6);
	for (unsigned w = 0; w < WORKERS; w++) {
		vrx_encoder_t e = vrx_frame_encoder(&frame, w);
		for (unsigned j = 0; j < PER; j++) {
			vrx_gcmd_indexed_t draw = {
			.geometry       = {.vertices = {vertices, (w % 2) * 60, 60}, .indices = {indices, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3},
			.instance_owner = w < 2 ? matrices.instance_owner : tail.instance_owner,
			.instances      = w < 2 ? matrices.destination : tail.destination,
			.instance_count = 1,
			.flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
			vrx_draw_t meta = {.phase = j % 2, .sequence = j * WORKERS + w};
			/* Invalid trailing slots on either side of the job boundary.
			 * The first matrix remains valid and sufficient for one instance. */
			if (which == UNTYPED && w == 1 && j == PER - 1)
				draw.instances.byte_offset += 64;
			if (which == OVERRUN && w == 2 && !j)
				draw.instances.byte_offset += 64;
			if (which == DUPLICATE && w == 2 && !j)
				meta.sequence = 0;
			assert(vrx_encoder_indexed(e, meta, &draw));
		}
	}
	assert(vrx_buffer_release(backend.resources, vertices));
	vrx_t2cmd_list_t   serial = {0}, parallel = {0};
	vrx_upload_plan_t *plan = backend.ring.uploads;
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		bool valid = which == DIFFERENT_MESH;
		assert(vrx_frame_compile(&frame, &serial, mode, NULL) == valid);
		uint8_t bytes[4096];
		memcpy(bytes, backend.ring.mapped_base, serial.staging_size);
		for (unsigned trial = 0; trial < 6; trial++) {
			pool.calls = 0;
			if (valid) {
				/* Abort after each joined stage, including completed writes. */
				pool.fail_call = trial + 1;
				assert(!vrx_compile(&frame, &parallel, mode, &pool.executor, (vrx_thresholds_t){0}));
				assert(pool.calls == pool.fail_call);
				pool.fail_call = 0;
			} else {
				assert(!vrx_compile(&frame, &parallel, mode, &pool.executor, (vrx_thresholds_t){0}));
				assert(pool.calls == (which == TABLE_LIMIT ? 3u : which == DUPLICATE ? 2u :
				                                                                       1u));
			}
			assert(!parallel.head && !parallel.stats.input_draws && !parallel.ring);
			assert(plan->state == VRX_SEALED && !plan->ordered && plan->used.count == 3);
			assert(plan->used.staging == 320 && plan->used.destination[VRX_FRAME_STORAGE] == 320);
			assert(!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &tail));
			if (valid) {
				memset(backend.ring.mapped_base + 320, 0xcd, serial.staging_size - 320);
				assert(vrx_compile(&frame, &parallel, mode, &pool.executor, (vrx_thresholds_t){0}));
				assert(parallel.stats.emitted_draws == WORKERS * PER && parallel.head == serial.head);
				assert(!memcmp(serial.buffer, parallel.buffer, serial.head));
				assert(parallel.staging_size == serial.staging_size && !memcmp(bytes, backend.ring.mapped_base, serial.staging_size));
			}
		}
	}
	pool_fini(&pool);
	vrx_t2cmd_list_fini(&serial);
	vrx_t2cmd_list_fini(&parallel);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

/* One encoder, one phase and a run larger than a job. Keep an effect
 * and a boundary inside a frame that otherwise has a global proof. */
static void single_phase(void)
{
	enum { N = 16384 };
	vrx_backend_t backend;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){N * 80, 256, 256, N * 80, N + 1});
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, N, N * sizeof(vrx_gcmd_indexed_t)}));
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 60), 0, 60},
	      .indices               = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6},
	      .vertex_stride         = 20,
	      .index_format          = VRX_INDEX_U16,
	      .count                 = 3},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE};
	test_pool_t pool = {.delay = true};
	pool_init(&pool, 4);
	vrx_t2cmd_list_t a = {0}, b = {0};
	for (unsigned n = N - 1; n <= N; n++) {
		test_begin(&backend, &frame);
		vrx_gring_slice_t matrices;
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, n, {1, 64, 64}}, &matrices));
		memset(matrices.cpu_ptr, 0, n * 64);
		vrx_encoder_t encoder = vrx_frame_encoder(&frame, 0);
		for (unsigned j = n; j--;) {
			draw.instances      = (vrx_buffer_slice_t){matrices.destination.buffer, j * 64, 64};
			draw.instance_owner = matrices.instance_owner;
			vrx_draw_t meta     = {.sequence = j, .flags = j == 11 ? VRX_SIDE_EFFECT : j == 34 ? VRX_BOUNDARY_BEFORE :
			                                                                                     0};
			assert(vrx_encoder_indexed(encoder, meta, &draw));
		}
		/* Even below the dispatch threshold an invalid pool must fail
		 * before sealing, discarding any previously published commands. */
		pool.calls                     = 0;
		const vrx_executor_t invalid[] = {{0, &pool, dispatch}, {.workers = 1}};
		for (unsigned i = 0; i < 2; ++i) {
			assert(!vrx_frame_compile(&frame, &b, VRX_COMPILE_OPTIMIZED, invalid + i));
			assert(!b.head && !b.ring && !b.plan_revision && !b.stats.input_draws);
			assert(backend.ring.uploads->state == VRX_RECORDING && !pool.calls);
		}
		assert(vrx_frame_compile(&frame, &a, VRX_COMPILE_OPTIMIZED, NULL));
		assert(a.stats.emitted_draws == 4 && a.staging_size == n * 80);
		uint8_t *copy = malloc(a.staging_size);
		assert(copy);
		memcpy(copy, backend.ring.mapped_base, a.staging_size);
		const vrx_executor_t one = {1, &pool, dispatch};
		assert(vrx_frame_compile(&frame, &b, VRX_COMPILE_OPTIMIZED, &one));
		assert(!pool.calls && a.head == b.head && !memcmp(a.buffer, b.buffer, a.head));
		assert(a.staging_size == b.staging_size && !memcmp(copy, backend.ring.mapped_base, b.staging_size));
		for (unsigned trial = 0; trial < 4; trial++) {
			if (n == N) {
				/* Fail after joined validation or instance writes. Retry
				 * through the public entry using the same sealed inputs. */
				pool.calls     = 0;
				pool.fail_call = 1 + trial % 2;
				assert(!vrx_frame_compile(&frame, &b, VRX_COMPILE_OPTIMIZED, &pool.executor));
				assert(pool.calls == pool.fail_call && !pool.context);
				assert(!b.head && !b.ring && !b.plan_revision && !b.stats.input_draws);
				vrx_upload_plan_t *plan = backend.ring.uploads;
				assert(plan->state == VRX_SEALED && !plan->ordered);
				assert(plan->used.count == 1 && plan->used.staging == n * 64);
				pool.fail_call = 0;
			}
			pool.calls = 0;
			memset(backend.ring.mapped_base + n * 64, 0xcd, n * 16);
			assert(vrx_frame_compile(&frame, &b, VRX_COMPILE_OPTIMIZED, &pool.executor));
			assert(pool.calls == (n == N ? 2u : 0u));
			assert(a.head == b.head && !memcmp(a.buffer, b.buffer, a.head));
			assert(a.staging_size == b.staging_size && !memcmp(copy, backend.ring.mapped_base, b.staging_size));
		}
		/* The same inputs yield n reference draws. Only these reach the
		 * emission threshold, including a large uncoalesced copy prefix. */
		pool.calls = 0;
		assert(vrx_frame_compile(&frame, &a, VRX_COMPILE_REFERENCE, NULL));
		assert(a.stats.emitted_draws == n && a.stats.emitted_copies == n + 1);
		memset(backend.ring.mapped_base + n * 64, 0xcd, n * 16);
		assert(vrx_frame_compile(&frame, &b, VRX_COMPILE_REFERENCE, &pool.executor));
		assert(pool.calls == (n == N ? 4u : 0u));
		assert(a.head == b.head && !memcmp(a.buffer, b.buffer, a.head));
		assert(b.staging_size == n * 80 && !memcmp(copy, backend.ring.mapped_base, b.staging_size));
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&backend, &b, &checked));
		free(copy);
		assert(vrx_backend_cancel(&backend));
	}
	pool_fini(&pool);
	vrx_t2cmd_list_fini(&a);
	vrx_t2cmd_list_fini(&b);
	assert(!b.buffer && !b.capacity && !b.workspace && !b.head && !b.ring);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

/* Each job starts after a draw. Exercise inherited slots, uniforms and
 * geometry, including cuts before empty phases and an empty pass. */
static void range_bindings(void)
{
	vrx_backend_t backend;
	test_backend_init(&backend, 256);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 8, 1024}));
	SDL_GPUTextureSamplerBinding pairs[2][4];
	vrx_sdlgpu_material_t        materials[2];
	for (unsigned m = 0; m < 2; m++) {
		for (unsigned i = 0; i < 4; i++)
			pairs[m][i] = (SDL_GPUTextureSamplerBinding){(SDL_GPUTexture *)&pairs[m && !(i % 2)][i], (SDL_GPUSampler *)&gpu};
		materials[m] = (vrx_sdlgpu_material_t){pairs[m], 4, NULL};
	}
	vrx_sdlgpu_views_t   *views       = vrx_sdlgpu_views(&backend);
	vrx_sdlgpu_pipeline_t pipelines[] = {views->pipelines[TEST_ARRAY_PIPELINE], views->pipelines[TEST_ARRAY_PIPELINE]};
	*views                            = (vrx_sdlgpu_views_t){pipelines, 2, materials, 2, NULL};
	vrx_phase_desc_t phases[3]        = {0};
	vrx_pass_desc_t  passes[]         = {{.phases = phases, .phase_count = 3}, {.id = 1}, {.id = 2, .phases = phases, .phase_count = 1}, {.id = 3}};
	assert(vrx_backend_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){passes, 4}));
	vrx_gcmd_array_t draw = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	for (unsigned i = 0; i < 8; i++) {
		draw.model_matrix[1] = i >= 3;
		vrx_draw_t meta      = {.pass = i >= 4 ? 2 : 0, .phase = i == 2 || i == 3 ? 2 : 0, .sequence = i, .material = i >= 2, .pipeline = i >= 6};
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &draw));
	}
	test_pool_t pool = {.delay = true};
	pool_init(&pool, 8);
	vrx_t2cmd_list_t a = {0}, b = {0};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; mode++) {
		assert(vrx_frame_compile(&frame, &a, mode, NULL));
		assert(a.stats.pipeline_changes == 3 && a.stats.material_changes == 4 && a.stats.sampler_changes == 14 && a.stats.buffer_changes == 3);
		vrx_t2cmd_list_fini(&b);
		b.capacity = a.head;
		b.buffer   = malloc(a.head);
		assert(b.buffer);
		const uint8_t *exact = b.buffer;
		for (unsigned trial = 0; trial < 8; trial++) {
			memset((void *)b.buffer, 0xcd, a.head);
			assert(vrx_compile(&frame, &b, mode, &pool.executor, (vrx_thresholds_t){0}));
			assert(exact == b.buffer && b.head == b.capacity && b.head == a.head && !memcmp(a.buffer, b.buffer, a.head));
			assert(b.stats.instances == 8 && b.stats.sampler_changes == 14 && b.stats.pipeline_changes == 3 && b.stats.material_changes == 4 && b.stats.buffer_changes == 3);
			vrx_validated_frame_t checked;
			assert(!vrx_validate_commands(&backend, &b, &checked));
		}
	}
	pool_fini(&pool);
	vrx_t2cmd_list_fini(&a);
	vrx_t2cmd_list_fini(&b);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

/* One producer tail leaves a twelve-byte gap to the first table.
 * Eleven records exactly fill both the byte budget and request log. */
static void suffix_capacity(bool partitioned, bool over)
{
	vrx_backend_t backend;
	uint32_t      base = partitioned ? 512 : 0;
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){base + 256, 256, 256, 256, over ? 14 : 13});
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 12, 1024}));
	test_begin(&backend, &frame);
	vrx_gring_slice_t matrix, tail;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrix));
	memset(matrix.cpu_ptr, 0, 64);
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 1, 1}}, &tail));
	memset(tail.cpu_ptr, 1, 1);
	memset(backend.ring.mapped_base + base + 68, 0xcd, 12);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3},
	.instance_owner = matrix.instance_owner,
	.instances      = matrix.destination,
	.instance_count = 1};
	for (unsigned i = 0; i < (over ? 12u : 11u); i++)
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = i}, &draw));
	vrx_t2cmd_list_t   list = {0};
	vrx_upload_plan_t *plan = backend.ring.uploads;
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; mode++) {
		assert(vrx_frame_compile(&frame, &list, mode, NULL) == !over);
		if (over) {
			assert(!list.head && plan->state == VRX_SEALED && plan->used.count == 2 && plan->used.staging == base + 68 && plan->used.destination[VRX_FRAME_STORAGE] == 68);
			continue;
		}
		assert(list.stats.requested_copies == 13 && list.stats.emitted_copies == (mode == VRX_COMPILE_REFERENCE ? 13u : 2u));
		assert(plan->used.count == 13 && plan->used.staging == base + 256 && plan->used.destination[VRX_FRAME_STORAGE] == 256);
		for (unsigned i = 0; i < 11; i++) {
			const vrx_upload_request_t *r = plan->requests + 2 + i;
			assert(r->bytes == 16 && r->source_offset == base + 80 + i * 16 && r->destination_offset == 80 + i * 16);
		}
		for (unsigned i = 68; i < 80; i++)
			assert(backend.ring.mapped_base[base + i] == 0xcd);
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&backend, &list, &checked));
		plan->requests[7].source_offset += 16;
		assert(vrx_validate_commands(&backend, &list, &checked));
		plan->requests[7].source_offset -= 16;
		assert(!vrx_validate_commands(&backend, &list, &checked));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

int main(void)
{
	size_t size = SIZE_MAX - 64;
	assert(vrx_t2_add_size(&size, 64) && size == SIZE_MAX);
	assert(!vrx_t2_add_size(&size, 1) && size == SIZE_MAX);
	range_bindings();
	for (unsigned i = 0; i < 4; i++)
		suffix_capacity(i & 1, i & 2);

	for (int i = DIFFERENT_MESH; i <= TABLE_LIMIT; i++)
		worker_boundaries(i);
	single_phase();
	planned(SUCCESS);
	planned(ALLOCATION);
	planned(EMISSION);
	group_selections(false);
	group_selections(true);
	reject_indivisible();
	reject_large_indivisible();
	reject_missing_pairs();
	return 0;
}
