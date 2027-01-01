#include "test_gpu.h"
#include "../src/rendering/vrx_t2.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>
#include <stdalign.h>

static int            token;
static unsigned       draws, vertex_binds, index_binds, storage_binds, uniforms, passes, pipeline_binds;
static SDL_GPUBuffer *vertex_buffer, *index_buffer, *transform_buffer;
static SDL_GPUBuffer *ring_buffers[3];
static unsigned       uploads;
static unsigned       submissions;
typedef struct {
	uint32_t buffer, source, destination, size;
} expected_upload_t;
static expected_upload_t expected[8];
static unsigned          expected_count;
static bool              no_swapchain, fail_copy, fail_submit;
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
	assert(pass && source && source->transfer_buffer && uploads < expected_count && !cycle);
	expected_upload_t e = expected[uploads];
	assert(source->offset == e.source);
	assert(destination->buffer == ring_buffers[e.buffer] &&
	       destination->offset == e.destination && destination->size == e.size);
	const unsigned char *bytes = (const unsigned char *)source->transfer_buffer + e.source;
	if (e.size == 8)
		assert(bytes[5] == 0 && bytes[6] == 0 && bytes[7] == 0);
	else if (e.size == 480) {
		assert(((const float *)bytes)[0] == 1 && ((const float *)bytes)[32] == 3);
		const vrx_instance_record_t *indices = (const vrx_instance_record_t *)(bytes + 384);
		for (unsigned i = 0; i < 6; ++i)
			assert(indices[i].byte_offset == i * 64);
	} else if (!submissions)
		assert(!memcmp(bytes, "\1\2\3\0", 4));
	++uploads;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass)
{
	assert(pass && uploads == expected_count);
}

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *commands,
const SDL_GPUColorTargetInfo *target, Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	assert(commands && target && count == 1 && !depth);
	assert(uploads == expected_count);
	assert(target->load_op == (passes == 0 ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD));
	if (!submissions && !passes)
		assert(target->clear_color.r == 0.25f && target->clear_color.g == 0.5f && target->clear_color.b == 0.75f && target->clear_color.a == 1);
	assert(target->store_op == (passes ? SDL_GPU_STOREOP_DONT_CARE : SDL_GPU_STOREOP_STORE));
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
		const uint32_t expected[] = {24, 26};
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

static void reject_upload(vrx_backend_t *backend, const vrx_t2cmd_list_t *list, unsigned i,
vrx_t2cmd_upload_buffer_t invalid)
{
	uint8_t                  *data = (uint8_t *)list->buffer + sizeof(vrx_t2cmd_op_t) + i * sizeof(invalid);
	vrx_t2cmd_upload_buffer_t saved;
	memcpy(&saved, data, sizeof(saved));
	memcpy(data, &invalid, sizeof(invalid));
	assert(!vrx_backend_submit(backend, list) && gpu.mapped);
	memcpy(data, &saved, sizeof(saved));
}

int main(void)
{
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 1024}));
	vrx_t2cmd_list_t list = {0};

	vrx_backend_t      backend;
	vrx_frame_limits_t limits = {CAPACITY, 256, 512, CAPACITY, 16};
	test_backend_init_limits(&backend, &limits);
	const vrx_phase_desc_t phases[2]     = {{0}, {0}};
	vrx_pass_desc_t        passes_desc[] = {
    {.id = 22, .phases = phases, .phase_count = 2, .color.clear = {0.25f, 0.5f, 0.75f, 1}},
    {.id = 1, .phases = phases, .phase_count = 1, .color = {.load = VRX_LOAD, .store = VRX_STORE_DISCARD}},
    };
	assert(vrx_backend_begin(&backend));
	assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){passes_desc, 2}));
	passes_desc[0].color.clear[0] = 1; /* caller declarations no longer borrowed */
	assert(backend.ring.frame_index == 0);
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 3, 1}}, &slice));
	memcpy(slice.cpu_ptr, "\1\2\3", 3);
	vrx_gring_slice_t transform_a, transform_b;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &transform_a));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 4, {1, 64, 64}}, &transform_b));
	memset(transform_a.cpu_ptr, 0, 2 * sizeof(float[16]));
	memset(transform_b.cpu_ptr, 0, 4 * sizeof(float[16]));
	((float *)transform_a.cpu_ptr)[0] = 1.0f;
	((float *)transform_b.cpu_ptr)[0] = 3.0f;
	for (unsigned i = 0; i < SDL_arraysize(ring_buffers); ++i)
		ring_buffers[i] = (SDL_GPUBuffer *)&gpu.buffers[i];
	assert(gpu.buffers[0].usage == SDL_GPU_BUFFERUSAGE_VERTEX);
	assert(gpu.buffers[1].usage == SDL_GPU_BUFFERUSAGE_INDEX);
	assert(gpu.buffers[2].usage == (SDL_GPU_BUFFERUSAGE_INDIRECT | SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE));
	assert(gpu.buffers[0].size == limits.vertex_bytes * VRX_FRAMES_IN_FLIGHT);
	assert(gpu.buffers[1].size == limits.index_bytes * VRX_FRAMES_IN_FLIGHT);
	assert(gpu.buffers[2].size == limits.storage_bytes * VRX_FRAMES_IN_FLIGHT);
	transform_buffer = ring_buffers[2];

	/* One index allocation can be viewed using two element widths. */
	static int external[2];
	vertex_buffer = (SDL_GPUBuffer *)&external[0];
	index_buffer  = (SDL_GPUBuffer *)&external[1];
	vrx_buffer_handle_t vertices, indices;
	vrx_buffer_desc_t   desc = {128, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "vertices"};
	assert(vrx_sdlgpu_backend_import_buffer(&backend, vertex_buffer, &desc, &vertices));
	desc = (vrx_buffer_desc_t){128, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "indices"};
	assert(vrx_sdlgpu_backend_import_buffer(&backend, index_buffer, &desc, &indices));
	vrx_gcmd_indexed_t indexed = {
	.geometry = {
	.vertices      = {vertices, 8, 120},
	.indices       = {indices, 2, 6},
	.vertex_stride = 4,
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.instance_count = 2,
	.instance_owner = transform_a.instance_owner,
	.instances      = transform_a.destination,
	};
	vrx_gcmd_array_t array = {
	.model_matrix   = {2},
	.geometry       = {.vertices = {vertices, 12, 116}, .vertex_stride = 4, .count = 7},
	.instance_count = 3,
	};
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pipeline = TEST_ARRAY_PIPELINE, .pass = 22, .phase = 1}, &array));
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 22}, &indexed));
	indexed.instances             = transform_b.destination;
	indexed.instance_owner        = transform_b.instance_owner;
	indexed.geometry.indices      = (vrx_buffer_slice_t){indices, 4, 20};
	indexed.geometry.index_format = VRX_INDEX_U32;
	indexed.geometry.count        = 5;
	indexed.instance_count        = 4;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 1, .sequence = 0}, &indexed));
	assert(vrx_buffer_release(backend.resources, indices));
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &indexed));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	expected_count = 2;
	expected[0]    = (expected_upload_t){0, 0, 0, 4};
	expected[1]    = (expected_upload_t){2, 64, 0, 480};
	assert(list.staging_size == 544);
	/* A static registration is never a legal frame upload destination. */
	vrx_t2cmd_upload_buffer_t invalid;
	memcpy(&invalid, list.buffer + sizeof(vrx_t2cmd_op_t), sizeof(invalid));
	invalid.destination.buffer = vertices;
	reject_upload(&backend, &list, 0, invalid);
	const vrx_compile_stats_t *stats = &list.stats;
	assert(stats->input_draws == 3 && stats->emitted_draws == 3 && !stats->batches);
	assert(stats->instances == 9 && stats->pipeline_changes == 3 && stats->material_changes == 3);
	assert(stats->buffer_changes == 9 && stats->requested_copies == 5 && stats->emitted_copies == 2);
	assert(stats->useful_bytes == 3 + 6 * (64 + 16) && stats->transferred_bytes == 484);
	assert(vrx_buffer_release(backend.resources, vertices));
	assert(!vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 22}, &array));
	size_t         list_size   = list.head;
	const uint8_t *list_buffer = list.buffer;
	assert(vrx_backend_submit(&backend, &list));
	assert(list.head == list_size && list.buffer == list_buffer);
	assert(draws == 3 && vertex_binds == 3 && index_binds == 2 && storage_binds == 4 && uniforms == 3);
	assert(passes == 2 && pipeline_binds == 3 && uploads == 2);

	/* Exercise empty, stale, malformed, and nonzero-slot frame lists. */
	test_begin(&backend, &frame);
	assert(backend.ring.frame_index == 1);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	vrx_t2cmd_op_t first;
	memcpy(&first, list.buffer, sizeof(first));
	assert(first.op == VRX_T2OP_BEGIN_RENDER_PASS && list.staging_size == 0);
	vrx_t2cmd_render_pass_t bad_pass;
	memcpy(&bad_pass, list.buffer, sizeof(bad_pass));
	bad_pass.color.load = VRX_LOAD;
	memcpy((uint8_t *)list.buffer, &bad_pass, sizeof(bad_pass));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	bad_pass.color.load  = VRX_CLEAR;
	bad_pass.color.store = (vrx_store_op_t)42;
	memcpy((uint8_t *)list.buffer, &bad_pass, sizeof(bad_pass));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	assert(!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 1}}, &slice));
	assert(vrx_backend_cancel(&backend));
	test_begin(&backend, &frame);
	memset(backend.ring.mapped_base, 0xff, CAPACITY);
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 1}}, &slice));
	memset(slice.cpu_ptr, 1, 5);
	assert(slice.destination.byte_offset == CAPACITY && slice.destination.byte_size == 5);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(stats->requested_copies == 1 && stats->useful_bytes == 5);
	assert(stats->emitted_copies == 1 && stats->transferred_bytes == 8);
	vrx_t2cmd_upload_buffer_t upload;
	memcpy(&upload, list.buffer + sizeof(first), sizeof(upload));
	assert(upload.destination.buffer.id == slice.destination.buffer.id);
	assert(upload.destination.byte_offset == CAPACITY && upload.destination.byte_size == 8);
	assert(!upload.source_offset && upload.source_generation == list.generation);
	invalid = upload;
	invalid.destination.byte_offset += 4;
	reject_upload(&backend, &list, 0, invalid);
	invalid               = upload;
	invalid.source_offset = 4;
	reject_upload(&backend, &list, 0, invalid);
	invalid.source_offset = UINT32_MAX - 3;
	reject_upload(&backend, &list, 0, invalid);
	invalid                         = upload;
	invalid.destination.byte_offset = UINT32_MAX - 3;
	reject_upload(&backend, &list, 0, invalid);
	invalid                       = upload;
	invalid.destination.buffer.id = UINT64_MAX;
	reject_upload(&backend, &list, 0, invalid);
	invalid = upload;
	++invalid.source_generation;
	reject_upload(&backend, &list, 0, invalid);
	invalid                       = upload;
	invalid.destination.byte_size = 4;
	reject_upload(&backend, &list, 0, invalid);
	invalid.destination.byte_size = 0;
	reject_upload(&backend, &list, 0, invalid);
	invalid.destination.byte_size = UINT32_MAX - 3;
	reject_upload(&backend, &list, 0, invalid);
	invalid.destination.byte_size = 5;
	reject_upload(&backend, &list, 0, invalid);
	invalid    = upload;
	invalid.op = VRX_T2OP_END_COPY_PASS;
	reject_upload(&backend, &list, 0, invalid);
	vrx_t2cmd_op_t invalid_begin = {VRX_T2OP_BEGIN_RENDER_PASS};
	memcpy((uint8_t *)list.buffer, &invalid_begin, sizeof(invalid_begin));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	first.op = VRX_T2OP_BEGIN_COPY_PASS;
	memcpy((uint8_t *)list.buffer, &first, sizeof(first));
	assert(vrx_backend_cancel(&backend));
	test_begin(&backend, &frame);
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 1}}, &slice));
	memset(slice.cpu_ptr, 2, 5);
	assert(!vrx_backend_submit(&backend, &list));
	assert(strstr(SDL_GetError(), "Stale") && gpu.mapped);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	reject_upload(&backend, &list, 0, upload);
	uploads = passes = 0;
	expected[0]      = (expected_upload_t){2, 0, CAPACITY, 8};
	expected_count   = 1;
	assert(vrx_backend_submit(&backend, &list));
	assert(uploads == 1 && passes == 1);

	test_begin(&backend, &frame);
	assert(backend.ring.frame_index == 2);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	uploads = passes = 0;
	expected_count   = 0;
	assert(vrx_backend_submit(&backend, &list));
	assert(uploads == 0 && passes == 1);
	assert(!stats->requested_copies && !stats->emitted_copies && !stats->transferred_bytes && !stats->useful_bytes);

	test_begin(&backend, &frame);
	assert(backend.ring.frame_index == 0);
	assert(gpu.waits == 1);
	/* Separate stores with a source gap and a second destination, followed
	 * by a destination alignment gap. All four must survive in order. */
	vrx_gring_slice_t v, i;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 4, 4}}, &v));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 4, 4}}, &i));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 4, 4}}, &slice));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 4, 16}}, &slice));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(stats->emitted_copies == 4 && stats->transferred_bytes == 16);
	memcpy(&upload, list.buffer + sizeof(first), sizeof(upload));
	reject_upload(&backend, &list, 1, upload);
	reject_upload(&backend, &list, 2, upload);
	invalid                       = upload;
	invalid.destination.byte_size = 8;
	reject_upload(&backend, &list, 0, invalid);
	invalid               = upload;
	invalid.source_offset = 8;
	reject_upload(&backend, &list, 2, invalid);
	invalid.destination.byte_offset = 4;
	invalid.destination.byte_size   = 12;
	reject_upload(&backend, &list, 2, invalid);
	uploads = passes = 0;
	expected[0]      = (expected_upload_t){0, 0, 0, 4};
	expected[1]      = (expected_upload_t){1, 4, 0, 4};
	expected[2]      = (expected_upload_t){0, 8, 4, 4};
	expected[3]      = (expected_upload_t){0, 16, 16, 4};
	expected_count   = 4;
	assert(vrx_backend_submit(&backend, &list));
	assert(uploads == 4 && passes == 1);

	test_begin(&backend, &frame);
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 4, 1}}, &slice));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	uploads = passes = 0;
	no_swapchain     = true;
	unsigned before  = submissions;
	assert(vrx_backend_submit(&backend, &list));
	assert(backend.outcome == VRX_FRAME_SKIPPED);
	assert(submissions == before + 1 && uploads == 0 && passes == 0);
	no_swapchain = false;

	test_begin(&backend, &frame);
	assert(backend.ring.frame_index == 2);
	array.geometry.vertices.buffer = test_buffer(&backend, VRX_BUFFER_VERTEX, 128);
	test_buffer_t *partial         = &gpu.buffers[gpu.created - 1];
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pipeline = TEST_ARRAY_PIPELINE, .sequence = 0}, &array));
	assert(vrx_buffer_release(backend.resources, array.geometry.vertices.buffer));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 4, 1}}, &slice));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	fail_copy = true;
	before    = submissions;
	assert(!vrx_backend_submit(&backend, &list));
	assert(backend.outcome == VRX_FRAME_FAILED);
	assert(submissions == before + 1 && !partial->released);
	fail_copy = false;

	test_begin(&backend, &frame);
	assert(backend.ring.frame_index == 0);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	expected_count = 0;
	fail_submit    = true;
	assert(!vrx_backend_submit(&backend, &list));
	assert(!vrx_backend_begin(&backend));
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
	assert(vrx_backend_fini(&backend));
	assert(partial->released && gpu.idle == 1 && gpu.fences == 6 && gpu.created == gpu.released && !gpu.transfers);
	return 0;
}
