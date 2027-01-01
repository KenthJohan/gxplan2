/* Exercise ordering through the public encoder and emitted shader inputs.
 * No compiler headers, sort keys or implementation comparators. */
#include "test_gpu.h"
#include "../src/rendering/vrx_t2.h"
#include <stdlib.h>
#include <string.h>

static void declarations(void)
{
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 512}));
	assert(vrx_backend_begin(&backend));
	vrx_phase_desc_t phase     = {0};
	vrx_pass_desc_t  passes[2] = {{.id = 255, .phases = &phase, .phase_count = 1}, {.id = 3, .color.load = VRX_LOAD}};
	vrx_frame_desc_t desc      = {passes, 2};
#define BEGIN() vrx_frame_begin(&frame, backend.resources, &backend.ring, &desc)
	desc.pass_count = 257;
	assert(!BEGIN());
	desc.pass_count = 0;
	assert(!BEGIN());
	desc.pass_count = 2;
	passes[1].id    = 255;
	assert(!BEGIN());
	passes[1].id = 256;
	assert(!BEGIN());
	passes[1].id        = 3;
	passes[0].target.id = 1;
	assert(!BEGIN());
	passes[0].target.id  = 0;
	passes[0].color.load = VRX_LOAD;
	assert(!BEGIN());
	passes[0].color.load  = VRX_LOAD_DISCARD;
	passes[0].color.store = VRX_STORE_DISCARD;
	assert(!BEGIN());
	passes[0].color.store = VRX_STORE;
	passes[1].phase_count = 1;
	assert(!BEGIN());
	passes[1].phase_count = 0;
	phase.order           = (vrx_phase_order_t)-1;
	assert(!BEGIN());
	phase.order           = VRX_PHASE_STRICT;
	passes[0].phase_count = 65537;
	assert(!BEGIN());
	vrx_phase_desc_t *many = calloc(65536, sizeof(*many));
	assert(many);
	passes[0].phase_count = 65536;
	passes[0].phases      = many;
	assert(BEGIN());
	free(many);
	assert(!vrx_frame_begin(&frame, backend.resources, &backend.ring, &test_desc));
#undef BEGIN
	vrx_gcmd_array_t draw = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12},
	                         .vertex_stride         = 4,
	                         .count                 = 3},
	.instance_count                    = 1};
	vrx_encoder_t    e    = vrx_frame_encoder(&frame, 0);
	assert(!vrx_encoder_array(e, (vrx_draw_t){.pass = 255, .phase = 65536}, &draw));
	assert(vrx_encoder_array(e, (vrx_draw_t){.pass = 255, .phase = 65535}, &draw));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(list.stats.emitted_draws == 1);
	assert(vrx_backend_cancel(&backend));
	assert(vrx_backend_begin(&backend));
	passes[0] = (vrx_pass_desc_t){0};
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &desc));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(list.head == 2 * (sizeof(vrx_t2cmd_render_pass_t) + sizeof(vrx_t2cmd_op_t)));
	assert(!list.stats.emitted_draws && !list.stats.emitted_copies);
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
	assert(vrx_backend_fini(&backend));
}

static const unsigned expected[] = {
0, 1, 2, 3,     /* default painter */
5, 4, 7, 6,     /* increasing depth */
10, 8, 11, 9,   /* decreasing depth, including a tie across materials */
14, 15, 13, 12, /* pipeline then material then depth */
18, 19, 16, 17, /* state then logical ID */
20,             /* second pass */
};

static void shuffled(void)
{
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){8, 24, 4096}));
	vrx_gcmd_array_t       draw        = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12},
	                                      .vertex_stride         = 4,
	                                      .count                 = 3},
	             .instance_count                    = 1};
	const uint32_t         depths[]    = {42, 0, UINT32_MAX, 42};
	const uint32_t         materials[] = {7, 7, 9, 6};
	const uint32_t         sequence[]  = {0, 0x1000000, 0x80000000, UINT32_MAX};
	const vrx_phase_desc_t phases[]    = {{0}, {VRX_PHASE_FRONT_TO_BACK}, {VRX_PHASE_BACK_TO_FRONT}, {VRX_PHASE_OPAQUE}, {VRX_PHASE_UNORDERED}};
	const vrx_pass_desc_t  passes[]    = {
    {.id = 72, .phase_count = 5, .phases = phases, .color.clear = {1, 0, 0, 1}},
    {.id = 1, .phase_count = 1, .phases = phases, .color.load = VRX_LOAD},
    };
	for (unsigned run = 0; run < 16; ++run) {
		assert(vrx_backend_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){passes, 2}));
		for (unsigned j = 0; j < 21; ++j) {
			unsigned id = (j * 5 + run) % 21, k = id % 4;
			draw.model_matrix[0] = id;
			vrx_draw_t meta      = {.pass = id == 20 ? 1 : 72, .phase = id == 20 ? 0 : id / 4, .depth = depths[k], .sequence = sequence[k], .pipeline = k == 2 ? 0 : 1, .material = materials[k]};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, (j + run) % (1u << (run % 4))), meta, &draw));
		}
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode, NULL));
			unsigned seen = 0, begun = 0, ended = 0;
			uint32_t pipe = 0, mat = 0;
			for (size_t cursor = 0; cursor < list.head;) {
				const uint8_t *data = list.buffer + cursor;
				uint32_t       op;
				memcpy(&op, data, sizeof(op));
				size_t width = vrx_t2_op_size(op);
				assert(width && width <= list.head - cursor);
				cursor += width;
				if (op == VRX_T2OP_BEGIN_RENDER_PASS) {
					vrx_t2cmd_render_pass_t cmd;
					memcpy(&cmd, data, sizeof(cmd));
					assert(begun < 2 && begun == ended && seen == 20 * begun);
					assert(cmd.color.load == passes[begun].color.load && cmd.color.clear[0] == passes[begun].color.clear[0]);
					pipe = mat = UINT32_MAX;
					++begun;
				} else if (op == VRX_T2OP_END_RENDER_PASS) {
					++ended;
				} else if (op == VRX_T2OP_BIND_PIPELINE || op == VRX_T2OP_BIND_MATERIAL) {
					vrx_t2cmd_bind_handle_t bind;
					memcpy(&bind, data, sizeof(bind));
					if (op == VRX_T2OP_BIND_PIPELINE)
						pipe = bind.handle;
					else
						mat = bind.handle;
				} else if (op == VRX_T2OP_PUSH_MODEL_MATRIX) {
					vrx_t2cmd_model_matrix_t push;
					memcpy(&push, data, sizeof(push));
					assert(seen < 21 && begun == ended + 1);
					unsigned id = expected[seen++];
					assert(push.matrix[0] == id);
					assert(pipe == (id % 4 == 2 ? 0u : 1u) && mat == materials[id % 4]);
				}
			}
			assert(begun == 2 && ended == 2 && seen == 21 && list.stats.emitted_draws == 21);
		}
		assert(vrx_backend_cancel(&backend));
	}
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
	assert(vrx_backend_fini(&backend));
}

/* Near red over far blue, both half opaque. A state-first inversion yields
 * 0.25 red. Exercise different materials on both shared and distinct pipelines. */
static void alpha(void)
{
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 1, 128}));
	vrx_gcmd_array_t       draw  = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12},
	                                .vertex_stride         = 4,
	                                .count                 = 3},
	       .instance_count                    = 1};
	const vrx_phase_desc_t phase = {VRX_PHASE_BACK_TO_FRONT};
	const vrx_pass_desc_t  pass  = {.phases = &phase, .phase_count = 1};
	for (unsigned pipe = 0; pipe < 2; ++pipe) {
		assert(vrx_backend_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &draw));
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 1), (vrx_draw_t){.pipeline = pipe, .material = 1, .sequence = 1, .depth = 1}, &draw));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode, NULL));
			float    red      = 0;
			uint32_t material = UINT32_MAX;
			for (size_t cursor = 0; cursor < list.head;) {
				vrx_t2cmd_op_t op;
				memcpy(&op, list.buffer + cursor, sizeof(op));
				if (op.op == VRX_T2OP_BIND_MATERIAL) {
					vrx_t2cmd_bind_handle_t bind;
					memcpy(&bind, list.buffer + cursor, sizeof(bind));
					material = bind.handle;
				}
				if (op.op == VRX_T2OP_DRAW_ARRAY)
					red = 0.5f * (red + (material == 0));
				assert(vrx_t2_op_size(op.op));
				cursor += vrx_t2_op_size(op.op);
			}
			assert(red == 0.5f && list.stats.emitted_draws == 2);
		}
		assert(vrx_backend_cancel(&backend));
	}
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
	assert(vrx_backend_fini(&backend));
}

static void intervals(void)
{
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 1024);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){3, 4, 512}));
	const vrx_phase_desc_t phases[] = {{VRX_PHASE_STRICT}, {VRX_PHASE_FRONT_TO_BACK}};
	const vrx_pass_desc_t  pass     = {.phases = phases, .phase_count = 2};
	assert(vrx_backend_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 10, {1, 64, 64}}, &matrices));
	memset(matrices.cpu_ptr, 0, 640);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	for (int id = 9; id >= 0; --id) {
		draw.instances      = matrices.destination;
		draw.instance_owner = matrices.instance_owner;
		draw.instances.byte_offset += id * 64;
		draw.instances.byte_size = 64;
		vrx_draw_t meta          = {.phase = id >= 3, .sequence = id, .depth = 9 - id, .flags = id == 5 ? VRX_BOUNDARY_BEFORE : id == 7 ? VRX_SIDE_EFFECT :
		                                                                                                                                  0};
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, id % 3), meta, &draw));
	}
	const unsigned order[] = {0, 1, 2, 4, 3, 6, 5, 7, 9, 8};
	const unsigned runs[]  = {3, 2, 2, 1, 2};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &list, mode, NULL));
		bool optimized = mode == VRX_COMPILE_OPTIMIZED;
		assert(list.stats.emitted_draws == (optimized ? 5 : 10) && list.stats.batches == (optimized ? 4 : 0));
		assert(list.stats.pipeline_changes == 1 && list.stats.material_changes == 1);
		unsigned draws = 0, seen = 0;
		uint32_t base = 0;
		for (size_t cursor = 0; cursor < list.head;) {
			const uint8_t *data = list.buffer + cursor;
			uint32_t       op;
			memcpy(&op, data, sizeof(op));
			if (op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
				vrx_t2cmd_instance_index_offset_t push;
				memcpy(&push, data, sizeof(push));
				base = push.index;
			} else if (op == VRX_T2OP_DRAW_INDEXED) {
				vrx_t2cmd_draw_t cmd;
				memcpy(&cmd, data, sizeof(cmd));
				assert(draws < list.stats.emitted_draws && cmd.instance_count == (optimized ? runs[draws] : 1));
				++draws;
				for (uint32_t i = 0; i < cmd.instance_count; ++i) {
					vrx_instance_record_t index;
					assert(seen < 10 && base == 40 + seen);
					memcpy(&index, backend.ring.mapped_base + base++ * sizeof(index), sizeof(index));
					assert(index.byte_offset == 64 * order[seen++]);
				}
			}
			assert(vrx_t2_op_size(op));
			cursor += vrx_t2_op_size(op);
		}
		assert(seen == 10);
	}
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
	assert(vrx_backend_fini(&backend));
}

/* Each worker is locally sorted. Duplicates may straddle a boundary,
 * have different state and occupy a dense range with a hole. */
static void duplicates(void)
{
	const uint32_t ids[][4] = {
	{0, 1, 1, 3}, {3, 7, 7, 15}, {0, 1, 1, UINT32_MAX}, {42, 42, 42, 42},
	{UINT32_MAX - 3, UINT32_MAX - 2, UINT32_MAX - 2, UINT32_MAX}};
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 2, 256}));
	vrx_gcmd_array_t       draw  = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	const vrx_phase_desc_t phase = {VRX_PHASE_OPAQUE};
	const vrx_pass_desc_t  pass  = {.phases = &phase, .phase_count = 1};
	for (size_t test = 0; test < SDL_arraysize(ids); test++) {
		assert(vrx_backend_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
		for (unsigned j = 0; j < 4; j++) {
			vrx_draw_t meta = {.sequence = ids[test][j], .material = j, .flags = j == 2 ? VRX_BOUNDARY_BEFORE : 0};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, j / 2), meta, &draw));
		}
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; mode++) {
			assert(!vrx_frame_compile(&frame, &list, mode, NULL));
			assert(!list.head && !list.stats.input_draws);
		}
		assert(vrx_backend_cancel(&backend));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

/* Reuse the same workspace across fast and general paths. The middle
 * draw can invalidate a compatibility proof even when the last draw
 * returns to the first geometry, layout or permission. */
static void state_runs(void)
{
	enum { SHARED,
		GEOMETRY,
		LAYOUT,
		DIRECT,
		EFFECT,
		CUT,
		MANY,
		AGAIN };
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 1024);
	backend.max_instances_per_draw = 2;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 4, 512}));
	const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_STRICT}};
	const vrx_pass_desc_t  pass     = {.phases = phases, .phase_count = 2};
	vrx_gcmd_indexed_t     draw     = {
	        .geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 24), 0, 12},
	        .indices               = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6},
	        .vertex_stride         = 4,
	        .index_format          = VRX_INDEX_U16,
	        .count                 = 3}};
	for (unsigned test = SHARED; test <= AGAIN; test++) {
		assert(vrx_backend_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
		vrx_gring_slice_t matrices;
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 7, {1, 64, 64}}, &matrices));
		memset(matrices.cpu_ptr, 0, 448);
		for (unsigned j = 0; j < 6; j++) {
			unsigned   id     = (5 - j) % 3;
			bool       middle = j == 1;
			vrx_draw_t meta   = {.phase = j / 3, .sequence = UINT32_MAX - 8 + 4 * id, .material = UINT16_MAX};
			if (middle && test == EFFECT)
				meta.flags = VRX_SIDE_EFFECT;
			if (middle && test == CUT)
				meta.flags = VRX_BOUNDARY_BEFORE;
			draw.geometry.vertices.byte_offset = middle && test == GEOMETRY ? 12 : 0;
			draw.instance_count                = middle && test == MANY ? 2 : 1;
			draw.flags                         = middle && test == DIRECT ? 0 : VRX_GCMD_INDEXED_BATCHABLE;
			if (!middle || test != LAYOUT)
				draw.flags |= VRX_GCMD_INDEXED_LOGICAL_IDS;
			draw.instances      = (vrx_buffer_slice_t){matrices.destination.buffer, (id + 3 * meta.phase) * 64, draw.instance_count * 64};
			draw.instance_owner = matrices.instance_owner;
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, j % 2), meta, &draw));
		}
		for (int mode = VRX_COMPILE_REFERENCE; mode >= 0; --mode) {
			assert(vrx_frame_compile(&frame, &list, mode, NULL));
			bool     separate       = test == GEOMETRY || test == LAYOUT || test == DIRECT || test == EFFECT;
			unsigned expected_draws = separate ? 5 : 4;
			assert(list.stats.emitted_draws == (mode == VRX_COMPILE_REFERENCE ? 6 : expected_draws));
			unsigned emitted = 0;
			for (size_t pos = 0; pos < list.head;) {
				uint32_t op;
				memcpy(&op, list.buffer + pos, sizeof(op));
				if (op == VRX_T2OP_DRAW_INDEXED) {
					vrx_t2cmd_draw_t cmd;
					memcpy(&cmd, list.buffer + pos, sizeof(cmd));
					unsigned n = 1;
					if (mode == VRX_COMPILE_REFERENCE)
						n += test == MANY && emitted == 1;
					else if (emitted == expected_draws - 2)
						n = 2;
					else if (!separate && emitted < 2)
						n += test == MANY || emitted == (test == CUT);
					assert(cmd.instance_count == n);
					emitted++;
				}
				assert(vrx_t2_op_size(op));
				pos += vrx_t2_op_size(op);
			}
			assert(emitted == list.stats.emitted_draws);
			assert(list.stats.instances == 6u + (test == MANY));
			const vrx_instance_record_t *records = (const void *)(backend.ring.mapped_base + 448);
			unsigned                     seen    = 0;
			for (unsigned j = 0; j < 6; j++) {
				unsigned instances = 1 + (test == MANY && j == 1);
				for (unsigned k = 0; k < instances; k++) {
					vrx_instance_record_t rec = records[seen++];
					assert(rec.byte_offset == 64 * (j + k) && rec.local_id == k);
					assert(rec.sequence == (test == LAYOUT && j == 1 ? 0 : UINT32_MAX - 8 + 4 * (j % 3)));
				}
			}
		}
		assert(vrx_backend_cancel(&backend));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

int main(void)
{
	declarations();
	shuffled();
	alpha();
	intervals();
	duplicates();
	state_runs();
	return 0;
}
