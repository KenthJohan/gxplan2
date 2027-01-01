#include "churn.h"
#include "../src/rendering/vrx_t2.h"

static void setup(void)
{
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 8, 1024}));
	assert(!vrx_frame_begin(&frame, backend.resources, &backend.ring, &test_desc));
	vrx_t2cmd_list_init(&list);
	outcome = PRESENT;
	bound   = NULL;
	draws = cancellations = 0;
}

static bool record(vrx_buffer_handle_t handle)
{
	vrx_gcmd_array_t draw = {
	.geometry       = {.vertices = {handle, 0, 12}, .vertex_stride = 4, .count = 3},
	.instance_count = 1,
	};
	return vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pipeline = TEST_ARRAY_PIPELINE, .sequence = 0}, &draw);
}

static void test_descriptors(void)
{
	setup();
	vrx_resources_t    *r = backend.resources;
	vrx_buffer_handle_t handle;
	vrx_buffer_desc_t   desc = {0, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
	assert(!vrx_buffer_create(r, &desc, &handle));
	desc.byte_size = 12;
	desc.usage     = VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX;
	assert(!vrx_buffer_create(r, &desc, &handle));
	desc.usage = VRX_BUFFER_COPY_SRC;
	assert(!vrx_buffer_create(r, &desc, &handle));
	desc.memory = VRX_MEMORY_UPLOAD;
	assert(!vrx_sdlgpu_backend_import_buffer(&backend, (SDL_GPUBuffer *)&gpu, &desc, &handle));
	assert(vrx_buffer_create(r, &desc, &handle));
	assert(gpu.transfers == VRX_FRAMES_IN_FLIGHT + 1);
	test_begin(&backend, &frame);
	assert(record(handle) && !compile());
	assert(vrx_buffer_release(r, handle));
	assert(!vrx_buffer_release(r, handle));
	assert(!record(handle));
	assert(vrx_backend_cancel(&backend));
	assert(gpu.transfers == VRX_FRAMES_IN_FLIGHT);
	desc.memory = VRX_MEMORY_READBACK;
	assert(!vrx_buffer_create(r, &desc, &handle));
	desc.usage = VRX_BUFFER_COPY_DST;
	assert(vrx_buffer_create(r, &desc, &handle));
	assert(vrx_buffer_release(r, handle));
	assert(gpu.transfers == VRX_FRAMES_IN_FLIGHT);
	assert(!vrx_buffer_release(r, (vrx_buffer_handle_t){0}));
	assert(!vrx_buffer_release(r, (vrx_buffer_handle_t){UINT64_MAX}));
	vrx_buffer_handle_t old = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
	assert(!record(old));
	finish();

	setup();
	vrx_buffer_handle_t current = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
	test_begin(&backend, &frame);
	assert(!record(old) && !vrx_buffer_release(backend.resources, old));
	assert(record(current) && compile());
	finish();
}

static void test_indexed_pins(void)
{
	setup();
	vrx_buffer_handle_t v     = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
	vrx_buffer_handle_t i     = test_buffer(&backend, VRX_BUFFER_INDEX, 6);
	test_buffer_t      *index = &gpu.buffers[gpu.created - 1];
	test_begin(&backend, &frame);
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrices));
	vrx_encoder_t      worker = vrx_frame_encoder(&frame, 0);
	vrx_gcmd_indexed_t draw   = {
	  .geometry       = {.vertices = {v, 0, 12}, .indices = {i, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3, .vertex_stride = 4},
	  .instance_owner = matrices.instance_owner,
	  .instances      = matrices.destination,
	  .instance_count = 1};
	assert(vrx_encoder_indexed(worker, (vrx_draw_t){0}, &draw));
	assert(vrx_buffer_release(backend.resources, i) && !index->released);
	assert(!vrx_encoder_indexed(worker, (vrx_draw_t){.sequence = 1}, &draw));
	/* Failing on a released index must not pin the new vertex. */
	vrx_buffer_handle_t other     = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
	test_buffer_t      *unused    = &gpu.buffers[gpu.created - 1];
	draw.geometry.vertices.buffer = other;
	assert(!vrx_encoder_indexed(worker, (vrx_draw_t){.sequence = 1}, &draw));
	assert(vrx_buffer_release(backend.resources, other) && unused->released);
	assert(compile() && list.stats.input_draws == 1 && !index->released);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE) && !index->released);
	assert(vrx_backend_cancel(&backend) && index->released);
	finish();
}

static void test_retirement(void)
{
	setup();
	vrx_buffer_handle_t first    = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
	test_buffer_t      *original = &gpu.buffers[gpu.created - 1];
	test_begin(&backend, &frame);
	assert(record(first) && compile() && vrx_backend_submit(&backend, &list));
	assert(draws == 1 && bound == (SDL_GPUBuffer *)original);
	test_begin(&backend, &frame);
	assert(record(first));
	assert(vrx_buffer_release(backend.resources, first));
	assert(!record(first) && !original->released);
	/* Fill every other slot while the second recording still uses first. */
	vrx_buffer_desc_t   desc = {12, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
	vrx_buffer_handle_t replacement;
	while (vrx_buffer_create(backend.resources, &desc, &replacement))
		;
	assert(!vrx_buffer_create(backend.resources, &desc, &replacement));
	assert(compile());
	assert(!record(first));
	assert(vrx_backend_submit(&backend, &list));
	assert(draws == 2 && bound == (SDL_GPUBuffer *)original && !original->released);
	/* Exactly one free slot. Reuse it with both referencing fences outstanding. */
	assert(vrx_buffer_create(backend.resources, &desc, &replacement));
	assert(replacement.id != first.id);
	test_buffer_t *second = &gpu.buffers[gpu.created - 1];
	test_begin(&backend, &frame);
	assert(!record(first) && !vrx_buffer_release(backend.resources, first));
	assert(record(replacement) && compile());
	assert(vrx_backend_submit(&backend, &list));
	assert(draws == 3 && bound == (SDL_GPUBuffer *)second);
	assert(vrx_buffer_release(backend.resources, replacement));
	assert(!original->released && !second->released && !gpu.waits);

	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&backend));
	assert(!original->released && !second->released && !gpu.fences);
	gpu.fail_wait = false;
	test_begin(&backend, &frame);
	assert(gpu.fences == 1 && !original->released);
	assert(compile() && vrx_backend_submit(&backend, &list));
	test_begin(&backend, &frame);
	assert(gpu.fences == 2 && original->released && !second->released);
	gpu.fail_wait = true;
	assert(!vrx_backend_fini(&backend));
	assert(!second->released);
	gpu.fail_wait = false;
	finish();
}

static void test_abandoned_frames(void)
{
	setup();
	for (unsigned i = PRESENT; i <= SUBMIT_FAILED; ++i) {
		vrx_buffer_handle_t handle = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
		test_buffer_t      *buffer = &gpu.buffers[gpu.created - 1];
		test_begin(&backend, &frame);
		assert(record(handle) && compile());
		assert(vrx_buffer_release(backend.resources, handle));
		assert(!buffer->released);
		if (i == PRESENT) {
			assert(vrx_backend_cancel(&backend));
			assert(!vrx_backend_cancel(&backend));
			assert(!vrx_backend_submit(&backend, &list));
		} else {
			outcome = i;
			assert(vrx_backend_submit(&backend, &list) == (outcome == SKIP));
		}
		if (i == SUBMIT_FAILED) {
			assert(!vrx_backend_begin(&backend) && !buffer->released);
			gpu.fail_idle = true;
			assert(!vrx_backend_fini(&backend) && !buffer->released);
			gpu.fail_idle = false;
		} else {
			assert(buffer->released && !gpu.mapped && !draws);
		}
	}
	assert(draws == 1 && cancellations == 1);
	finish();
	assert(gpu.idle == 2 && gpu.fences == 1);
}

static vrx_gcmd_indexed_t dynamic_draw(void)
{
	vrx_gring_slice_t vertices, indices, matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 12, 4}}, &vertices));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 2}}, &indices));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrices));
	return (vrx_gcmd_indexed_t){
	.geometry = {
	.vertices      = vertices.destination,
	.indices       = indices.destination,
	.vertex_stride = 4,
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.instance_owner = matrices.instance_owner,
	.instances      = matrices.destination,
	.instance_count = 1,
	};
}

static void test_frame_identity(void)
{
	setup();
	test_begin(&backend, &frame);
	vrx_gcmd_indexed_t old = dynamic_draw();
	assert(!vrx_buffer_release(backend.resources, old.geometry.vertices.buffer));
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &old));
	assert(compile() && vrx_backend_cancel(&backend));
	assert(vrx_backend_begin(&backend));
	vrx_gcmd_indexed_t current = dynamic_draw();
	assert(current.instances.byte_offset == old.instances.byte_offset);
	assert(current.geometry.vertices.byte_offset == old.geometry.vertices.byte_offset);
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &current));
	assert(!compile());
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &test_desc));
	vrx_gcmd_indexed_t stale = current;
	stale.geometry.vertices  = old.geometry.vertices;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &stale));
	stale                  = current;
	stale.geometry.indices = old.geometry.indices;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &stale));
	stale           = current;
	stale.instances = old.instances;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &stale));
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &current));
	assert(compile());
	outcome = SKIP;
	assert(vrx_backend_submit(&backend, &list));
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&backend, &frame);
		assert(compile() && vrx_backend_submit(&backend, &list));
	}
	test_begin(&backend, &frame);
	assert(backend.ring.frame_index == 0);
	vrx_gcmd_indexed_t fresh = dynamic_draw();
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &current));
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &fresh) && compile());
	finish();
}

static SDL_GPUTextureSamplerBinding active[3], pairs[2][3];
static unsigned                     sampler_calls;
void SDLCALL                        SDL_BindGPUFragmentSamplers(SDL_GPURenderPass *pass, Uint32 first,
                       const SDL_GPUTextureSamplerBinding *bindings, Uint32 count)
{
	const unsigned slots[] = {0, 0, 2, 0}, sizes[] = {3, 1, 1, 3};
	assert(pass && sampler_calls < 4 && first == slots[sampler_calls] && count == sizes[sampler_calls]);
	for (uint32_t i = 0; i < count; ++i)
		active[first + i] = bindings[i];
	++sampler_calls;
}

/* Dropping a delta must fail even when the previous slot had the same
 * texture or sampler. The last range is mandatory after a pipeline reset. */
static void reject_missing_ranges(void)
{
	uint8_t *bytes    = (uint8_t *)list.buffer;
	unsigned rejected = 0;
	for (size_t cursor = 0; cursor < list.head;) {
		uint32_t op;
		memcpy(&op, bytes + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op);
		assert(size);
		if (op == VRX_T2OP_BIND_SAMPLERS) {
			vrx_t2cmd_samplers_t saved;
			memcpy(&saved, bytes + cursor, sizeof(saved));
			size_t remaining = list.head - cursor - size;
			memmove(bytes + cursor, bytes + cursor + size, remaining);
			list.head -= size;
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			list.head += size;
			memmove(bytes + cursor + size, bytes + cursor, remaining);
			memcpy(bytes + cursor, &saved, sizeof(saved));
			++rejected;
		}
		cursor += size;
	}
	assert(rejected == 4);
}

static void test_materials(void)
{
	setup();
	static int tokens[8];
	for (unsigned i = 0; i < 3; ++i)
		pairs[0][i] = pairs[1][i] = (SDL_GPUTextureSamplerBinding){(SDL_GPUTexture *)&tokens[i], (SDL_GPUSampler *)&tokens[i + 3]};
	pairs[1][0].texture               = (SDL_GPUTexture *)&tokens[6];
	pairs[1][2].sampler               = (SDL_GPUSampler *)&tokens[7];
	vrx_sdlgpu_material_t materials[] = {{pairs[0], 3, NULL}, {pairs[1], 3, NULL}, {pairs[1], 3, NULL}};
	vrx_sdlgpu_pipeline_t pipelines[] = {{.pipeline = (SDL_GPUGraphicsPipeline *)&tokens[0]}, {.pipeline = (SDL_GPUGraphicsPipeline *)&tokens[1]}};
	*vrx_sdlgpu_views(&backend)       = (vrx_sdlgpu_views_t){pipelines, 2, materials, 3, NULL};
	vrx_gcmd_array_t draw             = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		test_begin(&backend, &frame);
		const unsigned ids[] = {0, 0, 1, 2, 2};
		for (unsigned i = 0; i < 5; ++i) {
			vrx_draw_t meta = {.sequence = i, .pipeline = i == 4, .material = ids[i]};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &draw));
		}
		assert(vrx_frame_compile(&frame, &list, mode));
		assert(list.stats.material_changes == 4 && list.stats.sampler_changes == 8 && list.stats.buffer_changes == 2);
		reject_missing_ranges();
		sampler_calls = 0;
		assert(vrx_backend_submit(&backend, &list));
		assert(sampler_calls == 4);
		for (unsigned i = 0; i < 3; ++i)
			assert(active[i].texture == pairs[1][i].texture && active[i].sampler == pairs[1][i].sampler);
	}
	finish();
}

int main(void)
{
	test_descriptors();
	test_indexed_pins();
	test_retirement();
	test_abandoned_frames();
	test_frame_identity();
	test_materials();
	test_churn(NULL);
	return 0;
}
