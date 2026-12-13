#include "vrx_test_gpu.h"
#include "../vendor/vrx/src/compiler/plan.h"
#include "../vendor/vrx/src/backend/sdlgpu/internal.h"
#include <string.h>

/* Exercise the same phase jobs in different completion orders. Assembly
 * must consume the declared order, including empty phases. */
static bool shuffled(vrx_phase_plan_t *phases, uint32_t count, vrx_phase_job_t job, const vrx_inputs_t *inputs)
{
	const unsigned order[] = {3, 1, 4, 0, 2};
	assert(count == 5);
	for (unsigned i = 0; i < count; ++i)
		if (!job(phases + order[i], inputs))
			return false;
	return true;
}

enum failure { SUCCESS,
	ALLOCATION,
	EMISSION };

static void planned(enum failure failure)
{
	vrx_t2_sdlgpu_t    backend;
	vrx_frame_limits_t limits = {2560, 256, 256, 2048, failure == ALLOCATION ? 7 : 32};
	test_backend_init_limits(&backend, &limits);
	backend.max_instances_per_draw = 3;
	/* Missing final material fails emission after all tables and copies exist. */
	if (failure == EMISSION)
		backend.material_count = 1;
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 16, 2048}));
	vrx_t2cmd_list_t a = {0}, b = {0};
	vrx_phase_desc_t phases[5] = {0};
	vrx_pass_desc_t  pass      = {.phases = phases, .phase_count = 5};
	assert(vrx_t2_sdlgpu_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &(vrx_frame_desc_t){&pass, 1}));
	vrx_encoder_t     e = vrx_frame_encoder(&frame, 0);
	vrx_gring_slice_t matrices;
	assert(vrx_transforms_alloc(&backend.transforms, 5, &matrices));
	memset(matrices.cpu_ptr, 0, 320);
	/* Reserve vertices after matrices so optimized freeze must permute. */
	vrx_gring_slice_t vertices;
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_VERTEX, 24, 4, &vertices));
	memset(vertices.cpu_ptr, 1, 24);
	vrx_gcmd_indexed_t draw = {
	.geometry       = {.vertices = vertices.destination, .vertex_stride = 4, .indices = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6}, .index_format = VRX_INDEX_U16, .count = 3},
	.transforms     = matrices.destination,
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
		assert(vrx_encoder_array(e, (vrx_draw_t){.phase = 3, .sequence = i}, &array));
	draw.instance_count = 1;
	draw.flags          = VRX_GCMD_INDEXED_BATCHABLE;
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_indexed(e, (vrx_draw_t){.phase = 4, .sequence = 1 - i}, &draw));
	draw.flags |= VRX_GCMD_INDEXED_LOGICAL_IDS;
	assert(vrx_encoder_indexed(e, (vrx_draw_t){.phase = 4, .sequence = 77, .material = failure == EMISSION}, &draw));

	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &a, mode) == (failure == SUCCESS));
		if (failure != SUCCESS)
			assert(!a.head && backend.ring.uploads->used.count == 2);
		uint8_t bytes[2048];
		memcpy(bytes, backend.ring.mapped_base, a.staging_size);
		assert(vrx_compile(&frame, &b, mode, shuffled) == (failure == SUCCESS));
		if (failure != SUCCESS) {
			assert(backend.ring.uploads->state == VRX_SEALED && !backend.ring.uploads->ordered);
			assert(backend.ring.uploads->revision == (failure == EMISSION ? 2u * ((unsigned)mode + 1) : 0u));
			assert(!b.head && !b.stats.input_draws && backend.ring.uploads->used.count == 2);
			assert(backend.ring.uploads->used.staging == 512 + 320 && backend.ring.uploads->used.destination[VRX_FRAME_STORAGE] == 320);
			assert(!vrx_encoder_indexed(e, (vrx_draw_t){0}, &draw));
			continue;
		}
		assert(a.head == b.head && !memcmp(a.buffer, b.buffer, a.head));
		assert(a.staging_size == b.staging_size && !memcmp(bytes, backend.ring.mapped_base, a.staging_size));
		vrx_validated_frame_t checked;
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
					assert(rec.index == ids[seen] && rec.sequence == sequences[seen] && rec.local_id == ids[seen] && !rec.reserved);
					++seen;
				}
			}
			pos += vrx_t2_op_size(op);
		}
		assert(seen == 15 && arrays == 2 && pushes == 1);
	}
	vrx_t2cmd_list_free(&a);
	vrx_t2cmd_list_free(&b);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static void reject_indivisible(void)
{
	vrx_t2_sdlgpu_t backend;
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
		assert(vrx_transforms_alloc(&backend.transforms, 2, &matrices));
		draw.transforms = matrices.destination;
		draw.flags      = i ? VRX_GCMD_INDEXED_BATCHABLE : 0;
		vrx_draw_t meta = {.flags = i == 1 ? VRX_SIDE_EFFECT : 0};
		if (i == 2) {
			vrx_gcmd_array_t array = {.geometry = {.vertices = draw.geometry.vertices, .vertex_stride = 4, .count = 3}, .instance_count = 2};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &array));
		} else
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), meta, &draw));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode)
			assert(!vrx_frame_compile(&frame, &list, mode) && !list.head && backend.ring.uploads->used.count == 1);
		assert(vrx_t2_sdlgpu_cancel(&backend));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

static void reject_missing_pairs(void)
{
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, 256);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 256}));
	vrx_t2cmd_list_t             list        = {0};
	SDL_GPUTextureSamplerBinding bindings[]  = {{(SDL_GPUTexture *)&gpu, (SDL_GPUSampler *)&gpu}, {(SDL_GPUTexture *)&frame, (SDL_GPUSampler *)&gpu}};
	vrx_sdlgpu_material_t        materials[] = {{bindings, 1}, {bindings + 1, 1}};
	backend.materials                        = materials;
	backend.material_count                   = 2;
	test_begin(&backend, &frame);
	vrx_gcmd_array_t array = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = i, .material = i}, &array));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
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
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	invalid.first    = 0;
	invalid.material = 0;
	memcpy(bytes, &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	list.head -= sizeof(invalid);
	memmove(bytes, bytes + sizeof(invalid), list.head - last);
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_t2_sdlgpu_fini(&backend));
}

int main(void)
{
	planned(SUCCESS);
	planned(ALLOCATION);
	planned(EMISSION);
	reject_indivisible();
	reject_missing_pairs();
	return 0;
}
