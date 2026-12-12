#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <string.h>

static int tokens[24];
static alignas(256) unsigned char staging[1024];
static unsigned unmaps, acquisitions, swapchain_acquisitions, submissions, copies, passes, draws, uniforms;
static bool swapchain_missing;
static bool fail_wait, fail_map, fail_acquire, fail_swapchain, fail_cancel, fail_copy, fail_submit;
static uint32_t swapchain_width = 64, swapchain_height = 64;

SDL_GPUTextureFormat SDLCALL SDL_GetGPUSwapchainTextureFormat(SDL_GPUDevice *device, SDL_Window *window)
{
	assert(device && window);
	return SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
}

SDL_GPUCommandBuffer *SDLCALL SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *device)
{
	assert(device);
	++acquisitions;
	if (fail_acquire) {
		SDL_SetError("acquire failed");
		return NULL;
	}
	return (SDL_GPUCommandBuffer *)&tokens[0];
}

bool SDLCALL SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *commands, SDL_Window *window,
SDL_GPUTexture **texture, Uint32 *width, Uint32 *height)
{
	assert(commands && window && width && height);
	++swapchain_acquisitions;
	if (fail_swapchain)
		return SDL_SetError("swapchain failed");
	*texture = swapchain_missing ? NULL : (SDL_GPUTexture *)&tokens[1];
	*width = swapchain_width;
	*height = swapchain_height;
	return true;
}

bool SDLCALL SDL_CancelGPUCommandBuffer(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	if (fail_cancel)
		return SDL_SetError("cancel failed");
	return true;
}

bool SDLCALL SDL_WaitForGPUFences(SDL_GPUDevice *device, bool wait_all, SDL_GPUFence *const *fences, Uint32 count)
{
	assert(device && wait_all && fences && fences[0] && count == 1);
	return fail_wait ? SDL_SetError("wait failed") : true;
}

void *SDLCALL SDL_MapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer, bool cycle)
{
	assert(device && transfer && !cycle);
	if (fail_map) {
		SDL_SetError("map failed");
		return NULL;
	}
	return staging;
}

void SDLCALL SDL_UnmapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer);
	++unmaps;
}

SDL_GPUCopyPass *SDLCALL SDL_BeginGPUCopyPass(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	if (fail_copy) {
		SDL_SetError("copy failed");
		return NULL;
	}
	return (SDL_GPUCopyPass *)&tokens[2];
}

void SDLCALL SDL_UploadToGPUBuffer(SDL_GPUCopyPass *copy, const SDL_GPUTransferBufferLocation *source,
const SDL_GPUBufferRegion *destination, bool cycle)
{
	assert(copy && source->transfer_buffer && source->offset == 0 &&
	    destination->buffer == (SDL_GPUBuffer *)&tokens[3] && destination->offset == 4 &&
	    destination->size == 16 && !cycle);
	++copies;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *copy)
{
	assert(copy);
}

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *commands,
const SDL_GPUColorTargetInfo *color, Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	assert(commands && color && count == 1 && color->texture == (SDL_GPUTexture *)&tokens[6] &&
	    color->load_op == SDL_GPU_LOADOP_CLEAR && color->store_op == SDL_GPU_STOREOP_STORE &&
	    depth && depth->texture == (SDL_GPUTexture *)&tokens[7] &&
	    depth->load_op == SDL_GPU_LOADOP_CLEAR && depth->clear_depth == 1.0f);
	++passes;
	return (SDL_GPURenderPass *)&tokens[8];
}

void SDLCALL SDL_EndGPURenderPass(SDL_GPURenderPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_BindGPUGraphicsPipeline(SDL_GPURenderPass *pass, SDL_GPUGraphicsPipeline *pipeline)
{
	assert(pass && pipeline == (SDL_GPUGraphicsPipeline *)&tokens[9]);
}

void SDLCALL SDL_BindGPUVertexBuffers(SDL_GPURenderPass *pass, Uint32 slot,
const SDL_GPUBufferBinding *binding, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && binding->buffer == (SDL_GPUBuffer *)&tokens[3] && binding->offset == 4);
}

void SDLCALL SDL_BindGPUIndexBuffer(SDL_GPURenderPass *pass, const SDL_GPUBufferBinding *binding,
SDL_GPUIndexElementSize size)
{
	assert(pass && binding->buffer == (SDL_GPUBuffer *)&tokens[4] && binding->offset == 0 && size == SDL_GPU_INDEXELEMENTSIZE_16BIT);
}

void SDLCALL SDL_BindGPUVertexStorageBuffers(SDL_GPURenderPass *pass, Uint32 slot, SDL_GPUBuffer *const *buffers, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && buffers[0] == (SDL_GPUBuffer *)&tokens[5]);
}

void SDLCALL SDL_BindGPUFragmentSamplers(SDL_GPURenderPass *pass, Uint32 slot,
const SDL_GPUTextureSamplerBinding *bindings, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && bindings[0].texture == (SDL_GPUTexture *)&tokens[10] &&
	    bindings[0].sampler == (SDL_GPUSampler *)&tokens[11]);
}

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *commands, Uint32 slot, const void *data, Uint32 length)
{
	assert(commands && slot == 0 && length == sizeof(uint32_t) &&
	    *(const uint32_t *)data == (uniforms == 0 ? 9u : 42u));
	++uniforms;
}

void SDLCALL SDL_DrawGPUIndexedPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Sint32 vertex_offset, Uint32 first_instance)
{
	assert(pass && count == 3 && instances == 2 && first == 1 && vertex_offset == 0 && first_instance == 0);
	++draws;
}

void SDLCALL SDL_DrawGPUPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Uint32 first_instance)
{
	assert(pass && count == 4 && instances == 1 && first == 0 && first_instance == 0);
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
	return (SDL_GPUFence *)&tokens[12];
}

void SDLCALL SDL_ReleaseGPUFence(SDL_GPUDevice *device, SDL_GPUFence *fence)
{
	assert(device && fence);
}

void SDLCALL SDL_ReleaseGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer);
}

static void init_backend(vrx_sdlgpu_t *backend)
{
	memset(backend, 0, sizeof(*backend));
	backend->device = (SDL_GPUDevice *)&tokens[13];
	backend->window = (SDL_Window *)&tokens[14];
	backend->transfers[0] = (SDL_GPUTransferBuffer *)&tokens[15];
	assert(vrx_gring_allocator_init(&backend->ring, sizeof(staging)));
	assert(vrx_gring_begin(&backend->ring, 0, staging));
	backend->frame_active = true;
}

static void test_offscreen_commands(void)
{
	vrx_sdlgpu_t backend;
	init_backend(&backend);
	backend.frame_active = false;
	vrx_buffer_desc_t vertex_desc = {64, VRX_BUFFER_VERTEX};
	vrx_buffer_desc_t index_desc = {64, VRX_BUFFER_INDEX};
	vrx_buffer_desc_t storage_desc = {64, VRX_BUFFER_GRAPHICS_STORAGE};
	vrx_texture_desc_t color_desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET | VRX_TEXTURE_SAMPLED};
	vrx_texture_desc_t depth_desc = {32, 16, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_DEPTH_TARGET};
	vrx_texture_desc_t sampled_desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_SAMPLED};
	vrx_buffer_handle_t vertex, index, storage;
	vrx_texture_handle_t color, depth, sampled, alias;
	assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[3], &vertex_desc, &vertex));
	assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[4], &index_desc, &index));
	assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[5], &storage_desc, &storage));
	assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[6], &color_desc, &color));
	assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[7], &depth_desc, &depth));
	assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[10], &sampled_desc, &sampled));
	assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[6], &color_desc, &alias));
	backend.frame_active = true;
	vrx_sdlgpu_pipeline_t pipeline = {
		.pipeline = (SDL_GPUGraphicsPipeline *)&tokens[9],
		.color_format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		.depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
		.vertex_buffers = 1, .vertex_storage = 1, .fragment_samplers = 1, .vertex_uniforms = 1
	};
	backend.graphics_pipelines = &pipeline;
	backend.graphics_pipeline_count = 1;
	SDL_GPUSampler *samplers[] = {(SDL_GPUSampler *)&tokens[11]};
	backend.samplers = samplers;
	backend.sampler_count = 1;
	vrx_commands_t list;
	assert(vrx_commands_init(&list, 20, 64));
	assert(vrx_commands_reset(&list, &backend.ring));
	vrx_render_pass_desc_t pass = {
		.color = color, .depth = depth, .color_load = VRX_CLEAR, .color_store = VRX_STORE,
		.depth_load = VRX_CLEAR, .depth_store = VRX_STORE, .clear_depth = 1.0f
	};
	pipeline.vertex_uniforms = 1u << 4;
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_bind_pipeline(&list, 0));
	assert(vrx_commands_end_render(&list));
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(strstr(SDL_GetError(), "uniform slots") && backend.frame_active && acquisitions == 0);
	pipeline.vertex_uniforms = 1;
	pipeline.fragment_uniforms = 1u << 4;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(strstr(SDL_GetError(), "uniform slots") && backend.frame_active && acquisitions == 0);
	pipeline.fragment_uniforms = 0;
	uint32_t invalid_uniform = 7;
	for (int stage = VRX_STAGE_VERTEX; stage <= VRX_STAGE_FRAGMENT; ++stage) {
		assert(vrx_commands_reset(&list, &backend.ring));
		assert(vrx_commands_begin_render(&list, &pass));
		assert(vrx_commands_bind_pipeline(&list, 0));
		assert(vrx_commands_uniform(&list, stage, 4, &invalid_uniform, sizeof(invalid_uniform)));
		assert(vrx_commands_end_render(&list));
		assert(!vrx_sdlgpu_submit_commands(&backend, &list));
		assert(strstr(SDL_GetError(), "uniform data") && backend.frame_active && acquisitions == 0);
	}
	assert(vrx_commands_reset(&list, &backend.ring));
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_bind_pipeline(&list, 0));
	assert(vrx_commands_bind_sampler(&list, VRX_STAGE_FRAGMENT, 0, alias, 0));
	assert(vrx_commands_end_render(&list));
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(backend.frame_active && unmaps == 0 && acquisitions == 0);

	assert(vrx_commands_reset(&list, &backend.ring));
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&backend.ring, 16, 4, &slice));
	memset(slice.cpu_ptr, 7, 16);
	assert(vrx_commands_upload(&list, vertex, 4, slice.byte_offset, 16));
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_bind_pipeline(&list, 0));
	assert(vrx_commands_bind_vertex(&list, 0, vertex, 4));
	assert(vrx_commands_bind_index(&list, index, 0, 2));
	uint32_t initial_uniform = 9;
	assert(vrx_commands_uniform(&list, VRX_STAGE_VERTEX, 0, &initial_uniform, sizeof(initial_uniform)));
	vrx_commands_t part, too_small;
	assert(vrx_commands_init(&part, 8, 64));
	assert(vrx_commands_init(&too_small, 1, 64));
	assert(vrx_commands_reset(&part, &backend.ring));
	assert(vrx_commands_reset(&too_small, &backend.ring));
	assert(vrx_commands_bind_storage(&part, VRX_STAGE_VERTEX, 0, storage));
	assert(vrx_commands_bind_sampler(&part, VRX_STAGE_FRAGMENT, 0, sampled, 0));
	uint32_t uniform = 42;
	assert(vrx_commands_uniform(&part, VRX_STAGE_VERTEX, 0, &uniform, sizeof(uniform)));
	uniform = 0;
	assert(vrx_commands_draw_indexed(&part, 3, 2, 1, 0, 0));
	assert(vrx_commands_draw(&part, 4, 1, 0, 0));
	assert(!vrx_commands_append(&too_small, &part));
	assert(too_small.count == 0 && too_small.data_size == 0);
	assert(vrx_commands_append(&list, &part));
	assert(vrx_commands_draw_indexed(&list, 32, 1, 1, 0, 0));
	assert(vrx_commands_end_render(&list));
	uint32_t before_offset, before_size, after_offset, after_size;
	vrx_gring_get_dirty_range(&backend.ring, &before_offset, &before_size);
	for (int retry = 0; retry < 5; ++retry) {
		assert(!vrx_sdlgpu_submit_commands(&backend, &list));
		assert(strstr(SDL_GetError(), "indexed draw range"));
		vrx_gring_get_dirty_range(&backend.ring, &after_offset, &after_size);
		assert(after_offset == before_offset && after_size == before_size &&
		    backend.frame_active && acquisitions == 0 && unmaps == 0);
	}
	assert(vrx_commands_reset(&list, &backend.ring));
	assert(vrx_commands_upload(&list, vertex, 4, slice.byte_offset, 16));
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_bind_pipeline(&list, 0));
	assert(vrx_commands_bind_vertex(&list, 0, vertex, 4));
	assert(vrx_commands_bind_index(&list, index, 0, 2));
	assert(vrx_commands_uniform(&list, VRX_STAGE_VERTEX, 0, &initial_uniform, sizeof(initial_uniform)));
	assert(vrx_commands_append(&list, &part));
	assert(vrx_commands_end_render(&list));
	vrx_commands_fini(&part);
	vrx_commands_fini(&too_small);
	assert(vrx_sdlgpu_submit_commands(&backend, &list));
	assert(!backend.frame_active && acquisitions == 1 && swapchain_acquisitions == 0 &&
	    submissions == 1 && unmaps == 1 && copies == 1 && passes == 1 && draws == 2 && uniforms == 2);
	vrx_commands_fini(&list);
	vrx_sdlgpu_fini(&backend);
}

static void test_swapchain_retry(void)
{
	vrx_sdlgpu_t backend;
	init_backend(&backend);
	backend.frame_active = false;
	vrx_texture_desc_t depth_desc = {32, 16, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_DEPTH_TARGET};
	vrx_texture_handle_t depth;
	assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[7], &depth_desc, &depth));
	backend.frame_active = true;
	vrx_commands_t list;
	assert(vrx_commands_init(&list, 4, 0));
	assert(vrx_commands_reset(&list, &backend.ring));
	vrx_render_pass_desc_t pass = {
		.swapchain = true, .depth = depth, .color_load = VRX_CLEAR, .color_store = VRX_STORE,
		.depth_load = VRX_CLEAR, .depth_store = VRX_STORE, .clear_depth = 1.0f
	};
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_end_render(&list));
	unsigned before_unmaps = unmaps, before_submissions = submissions;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(strstr(SDL_GetError(), "swapchain extent") && backend.frame_active && !backend.backend_failed);
	assert(unmaps == before_unmaps && submissions == before_submissions + 1);
	assert(vrx_sdlgpu_abort(&backend) && !backend.frame_active);
	assert(vrx_sdlgpu_begin(&backend));
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(strstr(SDL_GetError(), "stale") && backend.frame_active);
	assert(vrx_commands_reset(&list, &backend.ring));
	pass.depth = (vrx_texture_handle_t){0};
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_end_render(&list));
	swapchain_missing = true;
	assert(vrx_sdlgpu_submit_commands(&backend, &list));
	assert(unmaps == before_unmaps + 2 && submissions == before_submissions + 2);
	swapchain_missing = false;
	vrx_commands_fini(&list);
	vrx_sdlgpu_fini(&backend);
}

static void test_failures(void)
{
	vrx_sdlgpu_t backend;
	init_backend(&backend);
	backend.frame_active = false;
	backend.ring.mapped_base = NULL;
	backend.fences[0] = (SDL_GPUFence *)&tokens[12];
	fail_wait = true;
	assert(!vrx_sdlgpu_begin(&backend));
	assert(backend.backend_failed && !backend.frame_active);
	fail_wait = false;
	backend.backend_failed = false;
	backend.fences[0] = NULL;
	fail_map = true;
	assert(!vrx_sdlgpu_begin(&backend));
	assert(backend.backend_failed && !backend.frame_active);
	fail_map = false;
	backend.backend_failed = false;
	assert(vrx_sdlgpu_begin(&backend));

	vrx_commands_t list;
	assert(vrx_commands_init(&list, 4, 0));
	assert(vrx_commands_reset(&list, &backend.ring));
	fail_acquire = true;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(backend.backend_failed && backend.frame_active);
	assert(!vrx_sdlgpu_begin(&backend));
	fail_acquire = false;
	backend.backend_failed = false;

	vrx_render_pass_desc_t pass = {.swapchain = true, .color_load = VRX_CLEAR, .color_store = VRX_STORE};
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_end_render(&list));
	fail_swapchain = true;
	fail_cancel = true;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(backend.backend_failed && backend.frame_active);
	assert(strstr(SDL_GetError(), "swapchain failed") && strstr(SDL_GetError(), "cancel failed"));
	fail_swapchain = false;
	fail_cancel = false;
	backend.backend_failed = false;

	assert(vrx_commands_reset(&list, &backend.ring));
	fail_submit = true;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(backend.backend_failed && !backend.frame_active);
	fail_submit = false;
	vrx_commands_fini(&list);
	vrx_sdlgpu_fini(&backend);

	init_backend(&backend);
	backend.frame_active = false;
	vrx_buffer_desc_t desc = {64, VRX_BUFFER_VERTEX};
	vrx_buffer_handle_t buffer;
	assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[3], &desc, &buffer));
	backend.frame_active = true;
	assert(vrx_commands_init(&list, 4, 0));
	assert(vrx_commands_reset(&list, &backend.ring));
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&backend.ring, 16, 4, &slice));
	assert(vrx_commands_upload(&list, buffer, 4, slice.byte_offset, 16));
	fail_copy = true;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(backend.backend_failed && !backend.frame_active && strstr(SDL_GetError(), "copy failed"));
	fail_copy = false;
	vrx_commands_fini(&list);
	vrx_sdlgpu_fini(&backend);
}

int main(void)
{
	test_offscreen_commands();
	test_swapchain_retry();
	test_failures();
	return 0;
}
