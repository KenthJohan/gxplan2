/* Exercise ordering through the public encoder and emitted shader inputs.
 * No compiler headers, sort keys or implementation comparators. */
#include "vrx_test_gpu.h"
#include "../vendor/vrx/src/vrx_t2.h"
#include <stdlib.h>
#include <string.h>

static void declarations(void)
{
	vrx_t2_sdlgpu_t  backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 512}));
	assert(vrx_t2_sdlgpu_begin(&backend));
	vrx_phase_desc_t phase     = {0};
	vrx_pass_desc_t  passes[2] = {{.id = 255, .phases = &phase, .phase_count = 1}, {.id = 3, .color.load = VRX_LOAD}};
	vrx_frame_desc_t desc      = {passes, 2};
#define BEGIN() vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc)
	desc.pass_count = 257;
	assert(!BEGIN());
	desc.pass_count = 0;
	assert(!BEGIN());
	desc.pass_count = 2;
	passes[1].id    = 255;
	assert(!BEGIN());
	passes[1].id = 256;
	assert(!BEGIN());
	passes[1].id           = 3;
	passes[0].color.target = (vrx_target_t)1;
	assert(!BEGIN());
	passes[0].color.target = VRX_FRAME_COLOR;
	passes[0].color.load   = VRX_LOAD;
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
	assert(!vrx_frame_begin(&frame, backend.resources, &backend.transforms, &test_desc));
#undef BEGIN
	vrx_gcmd_array_t draw = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12},
	                         .vertex_stride         = 4,
	                         .count                 = 3},
	.instance_count                    = 1};
	vrx_encoder_t    e    = vrx_frame_encoder(&frame, 0);
	assert(!vrx_encoder_array(e, (vrx_draw_t){.pass = 255, .phase = 65536}, &draw));
	assert(vrx_encoder_array(e, (vrx_draw_t){.pass = 255, .phase = 65535}, &draw));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(list.stats.emitted_draws == 1);
	assert(vrx_t2_sdlgpu_cancel(&backend));
	assert(vrx_t2_sdlgpu_begin(&backend));
	passes[0] = (vrx_pass_desc_t){0};
	assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(list.head == 2 * (sizeof(vrx_t2cmd_render_pass_t) + sizeof(vrx_t2cmd_op_t)));
	assert(!list.stats.emitted_draws && !list.stats.emitted_copies);
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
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
	vrx_t2_sdlgpu_t  backend;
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
		assert(vrx_t2_sdlgpu_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &(vrx_frame_desc_t){passes, 2}));
		for (unsigned j = 0; j < 21; ++j) {
			unsigned id = (j * 5 + run) % 21, k = id % 4;
			draw.model_matrix[0] = id;
			vrx_draw_t meta      = {.pass = id == 20 ? 1 : 72, .phase = id == 20 ? 0 : id / 4, .depth = depths[k], .sequence = sequence[k], .pipeline = k == 2 ? 0 : 1, .material = materials[k]};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, (j + run) % (1u << (run % 4))), meta, &draw));
		}
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode));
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
		assert(vrx_t2_sdlgpu_cancel(&backend));
	}
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

/* Near red over far blue, both half opaque. A state-first inversion yields
 * 0.25 red. Exercise different materials on both shared and distinct pipelines. */
static void alpha(void)
{
	vrx_t2_sdlgpu_t  backend;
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
		assert(vrx_t2_sdlgpu_begin(&backend));
		assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &(vrx_frame_desc_t){&pass, 1}));
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &draw));
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 1), (vrx_draw_t){.pipeline = pipe, .material = 1, .sequence = 1, .depth = 1}, &draw));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode));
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
		assert(vrx_t2_sdlgpu_cancel(&backend));
	}
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static void intervals(void)
{
	vrx_t2_sdlgpu_t  backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 1024);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){3, 4, 512}));
	const vrx_phase_desc_t phases[] = {{VRX_PHASE_STRICT}, {VRX_PHASE_FRONT_TO_BACK}};
	const vrx_pass_desc_t  pass     = {.phases = phases, .phase_count = 2};
	assert(vrx_t2_sdlgpu_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &(vrx_frame_desc_t){&pass, 1}));
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, 10, &matrices));
	memset(matrices.cpu_ptr, 0, 640);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16},
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	for (int id = 9; id >= 0; --id) {
		draw.transforms = matrices.destination;
		draw.transforms.byte_offset += id * 64;
		draw.transforms.byte_size = 64;
		vrx_draw_t meta           = {.phase = id >= 3, .sequence = id, .depth = 9 - id, .flags = id == 5 ? VRX_BOUNDARY_BEFORE : id == 7 ? VRX_SIDE_EFFECT :
		                                                                                                                                   0};
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, id % 3), meta, &draw));
	}
	const unsigned order[] = {0, 1, 2, 4, 3, 6, 5, 7, 9, 8};
	const unsigned runs[]  = {3, 2, 2, 1, 2};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &list, mode));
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
					assert(index.index == order[seen++]);
				}
			}
			assert(vrx_t2_op_size(op));
			cursor += vrx_t2_op_size(op);
		}
		assert(seen == 10);
	}
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

int main(void)
{
	declarations();
	shuffled();
	alpha();
	intervals();
	return 0;
}
