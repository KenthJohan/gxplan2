#include "vrx_test_gpu.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>
#include <stdalign.h>

static int            token;
static unsigned       draws, vertex_binds, index_binds, storage_binds, uniforms, passes, pipeline_binds;
static SDL_GPUBuffer *vertex_buffer, *index_buffer, *transform_buffer;
static SDL_GPUBuffer *ring_buffers[3];
static unsigned uploads;
static unsigned submissions;
static uint32_t expected_offset, expected_size = 544;
static bool no_swapchain, fail_copy, fail_submit;
enum { CAPACITY = 768 };

SDL_GPUCommandBuffer *SDLCALL SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *device)
{
	assert(device);
	return (SDL_GPUCommandBuffer *)&token;
}

bool SDLCALL SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *commands, SDL_Window *window,
SDL_GPUTexture **texture, Uint32 *width, Uint32 *height)
{
	assert(commands && window && !width && !height);
	assert(!gpu.mapped);
	*texture = no_swapchain ? NULL : (SDL_GPUTexture *)&token;
	return true;
}

SDL_GPUCopyPass *SDLCALL SDL_BeginGPUCopyPass(SDL_GPUCommandBuffer *commands)
{
	assert(commands && !gpu.mapped && uploads == 0);
	if (fail_copy) {
		SDL_SetError("copy failed");
		return NULL;
	}
	return (SDL_GPUCopyPass *)&token;
}

void SDLCALL SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *source,
const SDL_GPUBufferRegion *destination, bool cycle)
{
	assert(pass && source && source->transfer_buffer && source->offset == 0);
	assert(uploads < 3 && destination->buffer == ring_buffers[uploads] &&
	    destination->offset == expected_offset && destination->size == expected_size && !cycle);
	const unsigned char *source_bytes = (const unsigned char *)source->transfer_buffer;
	if (expected_size == 8)
		assert(source_bytes[6] == 0 && source_bytes[7] == 0);
	else
		assert(!memcmp(source_bytes, "\1\2\3", 3));
	++uploads;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass)
{
	assert(pass && uploads == 3);
}

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *commands,
const SDL_GPUColorTargetInfo *target, Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	assert(commands && target && count == 1 && !depth);
	assert(uploads == (expected_size ? 3u : 0u));
	assert(target->load_op == (passes == 0 ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD));
	++passes;
	return (SDL_GPURenderPass *)&token;
}

void SDLCALL SDL_EndGPURenderPass(SDL_GPURenderPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_BindGPUGraphicsPipeline(SDL_GPURenderPass *pass, SDL_GPUGraphicsPipeline *pipeline)
{
	assert(pass && pipeline);
	++pipeline_binds;
}

void SDLCALL SDL_BindGPUVertexBuffers(SDL_GPURenderPass *pass, Uint32 slot,
const SDL_GPUBufferBinding *bindings, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && bindings->buffer == vertex_buffer);
	assert(bindings->offset == (draws == 1 ? 12u : 8u));
	++vertex_binds;
}

void SDLCALL SDL_BindGPUVertexStorageBuffers(SDL_GPURenderPass *pass, Uint32 slot,
SDL_GPUBuffer *const *buffers, Uint32 count)
{
	assert(pass && slot <= 1 && count == 1 && buffers[0] == transform_buffer);
	++storage_binds;
}

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *commands, Uint32 slot,
const void *data, Uint32 length)
{
	assert(commands && slot == 0);
	if (length == sizeof(uint32_t)) {
		const uint32_t expected[] = {28, 30};
		assert(draws == 0 || draws == 2);
		assert(*(const uint32_t *)data == expected[draws == 0 ? 0 : 1]);
	} else {
		assert(length == 16 * sizeof(float) && draws == 1);
		assert(((const float *)data)[0] == 2.0f);
	}
	++uniforms;
}

void SDLCALL SDL_BindGPUIndexBuffer(SDL_GPURenderPass *pass, const SDL_GPUBufferBinding *binding,
SDL_GPUIndexElementSize size)
{
	assert(pass && binding->buffer == index_buffer);
	assert(binding->offset == (draws == 0 ? 2u : 4u));
	assert(size == (draws == 0 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT));
	++index_binds;
}

void SDLCALL SDL_DrawGPUIndexedPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Sint32 vertex_offset, Uint32 first_instance)
{
	assert(pass && (draws == 0 || draws == 2));
	assert(count == (draws == 0 ? 3u : 5u) && instances == (draws == 0 ? 2u : 4u));
	assert(first == 0 && vertex_offset == 0 && first_instance == 0);
	++draws;
}

void SDLCALL SDL_DrawGPUPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Uint32 first_instance)
{
	assert(pass && draws == 1 && count == 7 && instances == 3 && first == 0 && first_instance == 0);
	++draws;
}

SDL_GPUFence *SDLCALL SDL_SubmitGPUCommandBufferAndAcquireFence(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	++submissions;
	if (fail_submit) {
		SDL_SetError("submit failed");
		return NULL;
	}
	return (SDL_GPUFence *)&token;
}

static void check_upload_prefix(const vrx_t2cmd_list_t *list, uint32_t offset, uint32_t size)
{
	size_t cursor = 0;
	vrx_t2cmd_op_t op;
	memcpy(&op, list->buffer + cursor, sizeof(op));
	assert(op.op == VRX_T2OP_BEGIN_COPY_PASS);
	cursor += sizeof(op);
	for (uint32_t i = 0; i < VRX_DYNAMIC_BUFFER_COUNT; ++i) {
		vrx_t2cmd_upload_buffer_t upload;
		memcpy(&upload, list->buffer + cursor, sizeof(upload));
		assert(upload.op == VRX_T2OP_UPLOAD_BUFFER && upload.handle == i &&
		    upload.source_offset == 0 && upload.destination_offset == offset && upload.size == size);
		cursor += sizeof(upload);
	}
	memcpy(&op, list->buffer + cursor, sizeof(op));
	assert(op.op == VRX_T2OP_END_COPY_PASS);
	cursor += sizeof(op);
	memcpy(&op, list->buffer + cursor, sizeof(op));
	assert(op.op == VRX_T2OP_BEGIN_RENDER_PASS);
}

int main(void)
{
	vrx_stream_t stream;
	assert(vrx_stream_init(&stream, 1, 4, 1024));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_t2_sdlgpu_t backend;
	test_backend_init(&backend, CAPACITY);
	test_begin(&backend, &stream);
	assert(backend.ring.frame_index == 0);
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&backend.ring, 3, 1, &slice));
	memcpy(slice.cpu_ptr, "\1\2\3", 3);
	vrx_gring_slice_t transform_a, transform_b;
	assert(vrx_transforms_alloc(&backend.transforms, 2, &transform_a));
	assert(vrx_transforms_alloc(&backend.transforms, 4, &transform_b));
	memset(transform_a.cpu_ptr, 0, 2 * sizeof(float[16]));
	memset(transform_b.cpu_ptr, 0, 4 * sizeof(float[16]));
	((float *)transform_a.cpu_ptr)[0] = 1.0f;
	((float *)transform_b.cpu_ptr)[0] = 3.0f;
	for (unsigned i = 0; i < VRX_DYNAMIC_BUFFER_COUNT; ++i)
		ring_buffers[i] = (SDL_GPUBuffer *)&gpu.buffers[i];
	assert(gpu.buffers[0].usage == SDL_GPU_BUFFERUSAGE_VERTEX);
	assert(gpu.buffers[1].usage == SDL_GPU_BUFFERUSAGE_INDEX);
	assert(gpu.buffers[2].usage == SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
	assert(gpu.buffers[0].size == CAPACITY * VRX_FRAMES_IN_FLIGHT);
	transform_buffer = ring_buffers[2];

	/* One index allocation can be viewed using two element widths. */
	static int external[2];
	vertex_buffer = (SDL_GPUBuffer *)&external[0];
	index_buffer = (SDL_GPUBuffer *)&external[1];
	vrx_buffer_handle_t vertices, indices;
	vrx_buffer_desc_t desc = {128, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "vertices"};
	assert(vrx_t2_sdlgpu_import_buffer(&backend, vertex_buffer, &desc, &vertices));
	desc = (vrx_buffer_desc_t){128, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "indices"};
	assert(vrx_t2_sdlgpu_import_buffer(&backend, index_buffer, &desc, &indices));
	vrx_gcmd_indexed_t indexed = {
		.geometry = {
			.vertices = {vertices, 8, 120}, .indices = {indices, 2, 6}, .vertex_stride = 4,
			.index_format = VRX_INDEX_U16, .count = 3,
		},
		.instance_count = 2,
		.transforms = vrx_gring_buffer(transform_a, VRX_DYNAMIC_STORAGE_BUFFER),
	};
	vrx_gcmd_array_t array = {
		.model_matrix = {2},
		.geometry = {.vertices = {vertices, 12, 116}, .vertex_stride = 4, .count = 7},
		.instance_count = 3,
	};
	assert(vrx_stream_submit_array(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &array));
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 0), &indexed));
	indexed.transforms = vrx_gring_buffer(transform_b, VRX_DYNAMIC_STORAGE_BUFFER);
	indexed.geometry.indices = (vrx_buffer_slice_t){indices, 4, 20};
	indexed.geometry.index_format = VRX_INDEX_U32;
	indexed.geometry.count = 5;
	indexed.instance_count = 4;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(1, 0, 0, 0), &indexed));
	assert(vrx_buffer_release(backend.resources, indices));
	assert(!vrx_stream_submit_indexed(&stream, 0, 0, &indexed));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	check_upload_prefix(&list, 0, 544);
	const vrx_compile_stats_t *stats = &list.stats;
	assert(stats->input_draws == 3 && stats->emitted_draws == 3 && !stats->batches);
	assert(stats->instances == 9 && stats->pipeline_changes == 2 && stats->material_changes == 2);
	assert(stats->buffer_changes == 9 && stats->requested_copies == 5 && stats->emitted_copies == 3);
	assert(stats->useful_bytes == 3 + 6 * (64 + 16) && stats->transferred_bytes == 3 * 544);
	assert(vrx_buffer_release(backend.resources, vertices));
	vrx_stream_clear(&stream);
	memset(stream.buckets[0].arena.buffer, 0, stream.buckets[0].arena.capacity);
	size_t list_size = list.head;
	uint8_t *list_buffer = list.buffer;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(list.head == list_size && list.buffer == list_buffer);
	assert(draws == 3 && vertex_binds == 3 && index_binds == 2 && storage_binds == 4 && uniforms == 3);
	assert(passes == 2 && pipeline_binds == 2 && uploads == 3);

	/* Exercise empty, stale, malformed, and nonzero-slot frame lists. */
	test_begin(&backend, &stream);
	assert(backend.ring.frame_index == 1);
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	vrx_t2cmd_op_t first;
	memcpy(&first, list.buffer, sizeof(first));
	assert(first.op == VRX_T2OP_BEGIN_RENDER_PASS && list.staging_size == 0);
	assert(vrx_gring_alloc(&backend.ring, 5, 1, &slice));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(strstr(SDL_GetError(), "Stale") && gpu.mapped);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	check_upload_prefix(&list, CAPACITY, 8);
	/* Known replication: one five-byte request writes eight bytes to each buffer. */
	assert(stats->requested_copies == 1 && stats->useful_bytes == 5);
	assert(stats->emitted_copies == 3 && stats->transferred_bytes == 24);
	vrx_t2cmd_upload_buffer_t upload;
	memcpy(&upload, list.buffer + sizeof(first), sizeof(upload));
	vrx_t2cmd_upload_buffer_t invalid = upload;
	invalid.destination_offset += 4;
	memcpy(list.buffer + sizeof(first), &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	memcpy(list.buffer + sizeof(first), &upload, sizeof(upload));
	invalid = upload;
	invalid.source_offset = 4;
	memcpy(list.buffer + sizeof(first), &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	invalid = upload;
	invalid.handle = VRX_DYNAMIC_BUFFER_COUNT;
	memcpy(list.buffer + sizeof(first), &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	memcpy(list.buffer + sizeof(first), &upload, sizeof(upload));
	size_t second_upload = sizeof(first) + sizeof(upload);
	vrx_t2cmd_upload_buffer_t saved_second;
	memcpy(&saved_second, list.buffer + second_upload, sizeof(saved_second));
	invalid = saved_second;
	invalid.handle = upload.handle;
	memcpy(list.buffer + second_upload, &invalid, sizeof(invalid));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	memcpy(list.buffer + second_upload, &saved_second, sizeof(saved_second));
	vrx_t2cmd_op_t invalid_begin = {VRX_T2OP_BEGIN_RENDER_PASS};
	memcpy(list.buffer, &invalid_begin, sizeof(invalid_begin));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list) && gpu.mapped);
	first.op = VRX_T2OP_BEGIN_COPY_PASS;
	memcpy(list.buffer, &first, sizeof(first));
	assert(vrx_gring_alloc(&backend.ring, 1, 1, &slice));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(strstr(SDL_GetError(), "Stale") && gpu.mapped);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	assert(vrx_t2_sdlgpu_cancel(&backend));
	test_begin(&backend, &stream);
	vrx_stream_rsort(&stream);
	assert(vrx_gring_alloc(&backend.ring, 6, 1, &slice));
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(strstr(SDL_GetError(), "Stale") && gpu.mapped);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	unsigned char *staging = backend.ring.mapped_base;
	staging[6] = staging[7] = 0xff;
	uploads = passes = 0;
	expected_offset = CAPACITY;
	expected_size = 8;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(uploads == 3 && passes == 1);

	test_begin(&backend, &stream);
	assert(backend.ring.frame_index == 2);
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	uploads = passes = 0;
	expected_size = 0;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(uploads == 0 && passes == 1);
	assert(!stats->requested_copies && !stats->emitted_copies && !stats->transferred_bytes && !stats->useful_bytes);

	test_begin(&backend, &stream);
	assert(backend.ring.frame_index == 0);
	vrx_stream_rsort(&stream);
	assert(vrx_gring_alloc(&backend.ring, 4, 1, &slice));
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	uploads = passes = 0;
	no_swapchain = true;
	unsigned before = submissions;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(submissions == before + 1 && uploads == 0 && passes == 0);
	no_swapchain = false;

	test_begin(&backend, &stream);
	assert(backend.ring.frame_index == 1);
	array.geometry.vertices.buffer = test_buffer(&backend, VRX_BUFFER_VERTEX, 128);
	test_buffer_t *partial = &gpu.buffers[gpu.created - 1];
	assert(vrx_stream_submit_array(&stream, 0, 0, &array));
	assert(vrx_buffer_release(backend.resources, array.geometry.vertices.buffer));
	vrx_stream_rsort(&stream);
	assert(vrx_gring_alloc(&backend.ring, 4, 1, &slice));
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	fail_copy = true;
	before = submissions;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(submissions == before + 1 && !partial->released);
	fail_copy = false;

	test_begin(&backend, &stream);
	assert(backend.ring.frame_index == 2);
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED));
	expected_size = 0;
	fail_submit = true;
	assert(!vrx_t2_sdlgpu_submit(&backend, &list));
	assert(!vrx_t2_sdlgpu_begin(&backend));
	vrx_stream_fini(&stream);
	vrx_t2cmd_list_free(&list);
	assert(vrx_t2_sdlgpu_fini(&backend));
	assert(partial->released && gpu.idle == 1 && gpu.fences == 5 && gpu.created == gpu.released && !gpu.transfers);
	return 0;
}
