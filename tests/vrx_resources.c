#include "vrx_test_gpu.h"
#include "vrx_pool.h"
#ifdef VRX_BENCH_MEMORY
#include "../vendor/vrx/src/recording/packet.h"
#include <inttypes.h>
#include <stdio.h>
#endif
#include <stdlib.h>
#include <string.h>

/* Track the actual object bound and released, independently of registry slots. */
static enum { PRESENT,
	SKIP,
	ACQUIRE_FAILED,
	SWAPCHAIN_FAILED,
	SUBMIT_FAILED } outcome;
static SDL_GPUBuffer *bound;
static unsigned       draws, cancellations;

SDL_GPUCommandBuffer *SDLCALL SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *device)
{
	assert(device && !gpu.mapped);
	return outcome == ACQUIRE_FAILED ? NULL : (SDL_GPUCommandBuffer *)&gpu;
}

bool SDLCALL SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *commands, SDL_Window *window,
SDL_GPUTexture **texture, Uint32 *width, Uint32 *height)
{
	assert(commands && window && !width && !height);
	*texture = outcome == SKIP ? NULL : (SDL_GPUTexture *)&gpu;
	return outcome != SWAPCHAIN_FAILED;
}

bool SDLCALL SDL_CancelGPUCommandBuffer(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	++cancellations;
	return true;
}

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *commands,
const SDL_GPUColorTargetInfo *target, Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	assert(commands && target && count == 1 && !depth);
	return (SDL_GPURenderPass *)&gpu;
}

void SDLCALL SDL_EndGPURenderPass(SDL_GPURenderPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_BindGPUGraphicsPipeline(SDL_GPURenderPass *pass, SDL_GPUGraphicsPipeline *pipeline)
{
	assert(pass && pipeline);
}

void SDLCALL SDL_BindGPUVertexBuffers(SDL_GPURenderPass *pass, Uint32 slot,
const SDL_GPUBufferBinding *bindings, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && bindings->offset == 0);
	bound = bindings->buffer;
}

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *commands, Uint32 slot,
const void *data, Uint32 length)
{
	assert(commands && slot == 0 && data && (length == sizeof(float[16]) || length == sizeof(uint32_t)));
}

void SDLCALL SDL_DrawGPUPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Uint32 first_instance)
{
	assert(pass && bound && count == 3 && instances == 1 && !first && !first_instance);
	++draws;
}

SDL_GPUFence *SDLCALL SDL_SubmitGPUCommandBufferAndAcquireFence(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	return outcome == SUBMIT_FAILED ? NULL : (SDL_GPUFence *)&gpu;
}

static vrx_t2_sdlgpu_t  backend;
static vrx_frame_t      frame;
static vrx_t2cmd_list_t list;

static void setup(void)
{
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 8, 1024}));
	assert(!vrx_frame_begin(&frame, backend.resources, &backend.transforms, &test_desc));
	vrx_t2cmd_list_init(&list);
	outcome = PRESENT;
	bound   = NULL;
	draws = cancellations = 0;
}

static void finish(void)
{
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
	assert(gpu.created == gpu.released && !gpu.transfers && !gpu.mapped);
}

static bool record(vrx_buffer_handle_t handle)
{
	vrx_gcmd_array_t draw = {
	.geometry       = {.vertices = {handle, 0, 12}, .vertex_stride = 4, .count = 3},
	.instance_count = 1,
	};
	return vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw);
}

static bool compile(void)
{
	return vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED);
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
	assert(!vrx_t2_sdlgpu_import_buffer(&backend, (SDL_GPUBuffer *)&gpu, &desc, &handle));
	assert(vrx_buffer_create(r, &desc, &handle));
	assert(gpu.transfers == VRX_FRAMES_IN_FLIGHT + 1);
	test_begin(&backend, &frame);
	assert(record(handle) && !compile());
	assert(vrx_buffer_release(r, handle));
	assert(!vrx_buffer_release(r, handle));
	assert(!record(handle));
	assert(vrx_t2_sdlgpu_cancel(&backend));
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
	assert(vrx_transforms_alloc(&backend.transforms, 1, &matrices));
	vrx_encoder_t      worker = vrx_frame_encoder(&frame, 0);
	vrx_gcmd_indexed_t draw   = {
	  .geometry       = {.vertices = {v, 0, 12}, .indices = {i, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3, .vertex_stride = 4},
	  .transforms     = matrices.destination,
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
	assert(vrx_t2_sdlgpu_cancel(&backend) && index->released);
	finish();
}

static void test_retirement(void)
{
	setup();
	vrx_buffer_handle_t first    = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
	test_buffer_t      *original = &gpu.buffers[gpu.created - 1];
	test_begin(&backend, &frame);
	assert(record(first) && compile() && vrx_t2_sdlgpu_submit(&backend, &list));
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
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(draws == 2 && bound == (SDL_GPUBuffer *)original && !original->released);
	/* Exactly one free slot. Reuse it with both referencing fences outstanding. */
	assert(vrx_buffer_create(backend.resources, &desc, &replacement));
	assert(replacement.id != first.id);
	test_buffer_t *second = &gpu.buffers[gpu.created - 1];
	test_begin(&backend, &frame);
	assert(!record(first) && !vrx_buffer_release(backend.resources, first));
	assert(record(replacement) && compile());
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(draws == 3 && bound == (SDL_GPUBuffer *)second);
	assert(vrx_buffer_release(backend.resources, replacement));
	assert(!original->released && !second->released && !gpu.waits);

	gpu.fail_wait = true;
	assert(!vrx_t2_sdlgpu_begin(&backend));
	assert(!original->released && !second->released && !gpu.fences);
	gpu.fail_wait = false;
	test_begin(&backend, &frame);
	assert(gpu.fences == 1 && !original->released);
	assert(compile() && vrx_t2_sdlgpu_submit(&backend, &list));
	test_begin(&backend, &frame);
	assert(gpu.fences == 2 && original->released && !second->released);
	gpu.fail_wait = true;
	assert(!vrx_t2_sdlgpu_fini(&backend));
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
			assert(vrx_t2_sdlgpu_cancel(&backend));
			assert(!vrx_t2_sdlgpu_cancel(&backend));
			assert(!vrx_t2_sdlgpu_submit(&backend, &list));
		} else {
			outcome = i;
			assert(vrx_t2_sdlgpu_submit(&backend, &list) == (outcome == SKIP));
		}
		if (i == SUBMIT_FAILED) {
			assert(!vrx_t2_sdlgpu_begin(&backend) && !buffer->released);
			gpu.fail_idle = true;
			assert(!vrx_t2_sdlgpu_fini(&backend) && !buffer->released);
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
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_VERTEX, 12, 4, &vertices));
	assert(vrx_gring_alloc(&backend.ring, VRX_BUFFER_INDEX, 6, 2, &indices));
	assert(vrx_transforms_alloc(&backend.transforms, 1, &matrices));
	return (vrx_gcmd_indexed_t){
	.geometry = {
	.vertices      = vertices.destination,
	.indices       = indices.destination,
	.vertex_stride = 4,
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.transforms     = matrices.destination,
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
	assert(compile() && vrx_t2_sdlgpu_cancel(&backend));
	assert(vrx_t2_sdlgpu_begin(&backend));
	vrx_gcmd_indexed_t current = dynamic_draw();
	assert(current.transforms.byte_offset == old.transforms.byte_offset);
	assert(current.geometry.vertices.byte_offset == old.geometry.vertices.byte_offset);
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &current));
	assert(!compile());
	assert(vrx_frame_begin(&frame, backend.resources, &backend.transforms, &test_desc));
	vrx_gcmd_indexed_t stale = current;
	stale.geometry.vertices  = old.geometry.vertices;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &stale));
	stale                  = current;
	stale.geometry.indices = old.geometry.indices;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &stale));
	stale            = current;
	stale.transforms = old.transforms;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &stale));
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &current));
	assert(compile());
	outcome = SKIP;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&backend, &frame);
		assert(compile() && vrx_t2_sdlgpu_submit(&backend, &list));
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

static void test_materials(void)
{
	setup();
	static int tokens[8];
	for (unsigned i = 0; i < 3; ++i)
		pairs[0][i] = pairs[1][i] = (SDL_GPUTextureSamplerBinding){(SDL_GPUTexture *)&tokens[i], (SDL_GPUSampler *)&tokens[i + 3]};
	pairs[1][0].texture                  = (SDL_GPUTexture *)&tokens[6];
	pairs[1][2].sampler                  = (SDL_GPUSampler *)&tokens[7];
	vrx_sdlgpu_material_t    materials[] = {{pairs[0], 3}, {pairs[1], 3}, {pairs[1], 3}};
	SDL_GPUGraphicsPipeline *pipelines[] = {(SDL_GPUGraphicsPipeline *)&tokens[0], (SDL_GPUGraphicsPipeline *)&tokens[1]};
	backend.pipelines                    = pipelines;
	backend.pipeline_count               = 2;
	backend.materials                    = materials;
	backend.material_count               = 3;
	vrx_gcmd_array_t draw                = {.geometry = {.vertices = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12}, .vertex_stride = 4, .count = 3}, .instance_count = 1};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		test_begin(&backend, &frame);
		const unsigned ids[] = {0, 0, 1, 2, 2};
		for (unsigned i = 0; i < 5; ++i) {
			vrx_draw_t meta = {.sequence = i, .pipeline = i == 4, .material = ids[i]};
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &draw));
		}
		assert(vrx_frame_compile(&frame, &list, mode));
		assert(list.stats.material_changes == 4 && list.stats.sampler_changes == 8 && list.stats.buffer_changes == 2);
		sampler_calls = 0;
		assert(vrx_t2_sdlgpu_submit(&backend, &list));
		assert(sampler_calls == 4);
		for (unsigned i = 0; i < 3; ++i)
			assert(active[i].texture == pairs[1][i].texture && active[i].sampler == pairs[1][i].sampler);
	}
	finish();
}

static SDL_GPUBuffer *bound_index;
static unsigned       uploads;

SDL_GPUCopyPass *SDLCALL SDL_BeginGPUCopyPass(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	return (SDL_GPUCopyPass *)&gpu;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *src,
const SDL_GPUBufferRegion *dst, bool cycle)
{
	assert(pass && src->transfer_buffer && dst->buffer && !cycle && !gpu.mapped);
	++uploads;
}

void SDLCALL SDL_BindGPUVertexStorageBuffers(SDL_GPURenderPass *pass, Uint32 slot, SDL_GPUBuffer *const *buffers, Uint32 count)
{
	assert(pass && slot < 2 && *buffers && count == 1);
}

void SDLCALL SDL_BindGPUIndexBuffer(SDL_GPURenderPass *pass, const SDL_GPUBufferBinding *binding, SDL_GPUIndexElementSize size)
{
	assert(pass && !binding->offset && size == SDL_GPU_INDEXELEMENTSIZE_16BIT);
	bound_index = binding->buffer;
}

void SDLCALL SDL_DrawGPUIndexedPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances, Uint32 first, Sint32 offset, Uint32 base)
{
	assert(pass && bound && bound_index && count == 3 && instances == 1 && !first && !offset && !base);
	++draws;
}

static void test_churn(void)
{
	enum { N    = 16384,
		WORKERS = 4,
		FRAMES  = 60 };
	test_pool_t pool = {.delay = true, .profile = true};
	pool_init(&pool, WORKERS);
	test_backend_init_limits(&backend, &(vrx_frame_limits_t){80 * N, 256, 256, 80 * N, N + 1});
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){WORKERS, N / WORKERS, N / WORKERS * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_init(&list);
	outcome                                      = PRESENT;
	test_buffer_t *pending[VRX_FRAMES_IN_FLIGHT] = {0};
	unsigned       submitted                     = 0;
#ifdef VRX_BENCH_MEMORY
	puts("generation,slot,submitted,draws,t1_B,staging_B,t2_B,capacity_B,working_B,dispatches,inline_ns,parallel_ns,launch_ns,join_ns,startup_ns,pool_B,worker_B,arena_B,live_buffers");
#endif
	for (unsigned j = 0; j < FRAMES; ++j) {
		unsigned n    = j % 3 == 2 ? 64 : N;
		unsigned slot = submitted % VRX_FRAMES_IN_FLIGHT;
		test_begin(&backend, &frame);
		assert(backend.ring.frame_index == slot);
		for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
			if (pending[i])
				for (unsigned a = 0; a < 2; ++a)
					assert(pending[i][a].released == (i == slot));
		pending[slot]            = NULL;
		test_buffer_t      *pair = &gpu.buffers[gpu.created];
		vrx_buffer_handle_t v    = test_buffer(&backend, VRX_BUFFER_VERTEX, 12);
		vrx_buffer_handle_t i    = test_buffer(&backend, VRX_BUFFER_INDEX, 6);
		vrx_gring_slice_t   matrices;
		assert(vrx_transforms_alloc(&backend.transforms, n, &matrices));
		memset(matrices.cpu_ptr, j, 64 * n);
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v, 0, 12}, .indices = {i, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3, .vertex_stride = 4},
		.transforms     = matrices.destination,
		.instance_count = 1};
		draw.transforms.byte_size = 64;
		for (unsigned k = 0; k < n; ++k) {
			draw.transforms.byte_offset = matrices.destination.byte_offset + k * 64;
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, k % WORKERS), (vrx_draw_t){.sequence = k}, &draw));
		}
		assert(vrx_buffer_release(backend.resources, v) && vrx_buffer_release(backend.resources, i));
		assert(!vrx_buffer_release(backend.resources, v));
		uint64_t start = SDL_GetTicksNS();
		assert(compile());
		uint64_t inline_ns = SDL_GetTicksNS() - start;
		size_t   bytes = list.head, staging = list.staging_size;
		assert(staging == n * 80 && list.stats.emitted_draws == n);
		uint8_t *copy = malloc(bytes + staging);
		assert(copy);
		memcpy(copy, list.buffer, bytes);
		memcpy(copy + bytes, backend.ring.mapped_base, staging);
		memset((void *)list.buffer, 0xcd, bytes);
		memset(backend.ring.mapped_base + n * 64, 0xcd, n * 16);
		pool.calls = pool.dispatch = pool.join = 0;
		start                                  = SDL_GetTicksNS();
		assert(vrx_frame_compile_parallel(&frame, &list, VRX_COMPILE_OPTIMIZED, &pool.executor));
		uint64_t parallel_ns = SDL_GetTicksNS() - start;
		assert((n == N ? pool.calls >= 3 : pool.calls == 0));
		assert(list.head == bytes && list.staging_size == staging);
		assert(!memcmp(copy, list.buffer, bytes) && !memcmp(copy + bytes, backend.ring.mapped_base, staging));
		free(copy);
		assert(!pair[0].released && !pair[1].released);
		bool submit = j % 5 != 3;
		if (submit) {
			draws = uploads = 0;
			bound = bound_index = NULL;
			assert(vrx_t2_sdlgpu_submit(&backend, &list));
			assert(draws == n && uploads == 1 && bound == (SDL_GPUBuffer *)pair && bound_index == (SDL_GPUBuffer *)(pair + 1));
			assert(!pair[0].released && !pair[1].released);
			pending[slot] = pair;
			++submitted;
		} else {
			assert(vrx_t2_sdlgpu_cancel(&backend));
			assert(pair[0].released && pair[1].released);
		}
#ifdef VRX_BENCH_MEMORY
		printf("%u,%u,%u,%u,%" PRIu64 ",%zu,%zu,%zu,%" PRIu64 ",%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%zu,%zu,%zu,%u\n",
		j, slot, submit, n, list.stats.t1_bytes, staging, bytes, list.capacity, list.stats.peak_bytes, pool.calls, inline_ns, parallel_ns, pool.dispatch, pool.join, pool.startup, sizeof(pool), sizeof(vrx_worker_t), N / WORKERS * (sizeof(vrx_packet_t) + sizeof(vrx_gcmd_indexed_t)), gpu.created - gpu.released);
#else
		(void)inline_ns;
		(void)parallel_ns;
#endif
	}
	pool_fini(&pool);
	finish();
	assert(gpu.fences == submitted && gpu.waits == submitted);
}

int main(void)
{
	test_descriptors();
	test_indexed_pins();
	test_retirement();
	test_abandoned_frames();
	test_frame_identity();
	test_materials();
	test_churn();
	return 0;
}
