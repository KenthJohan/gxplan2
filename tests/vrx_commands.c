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
static vrx_swapchain_handle_t swapchain;
static SDL_Window *missing_window, *failing_window;
static bool multi_window_test;
static SDL_GPUTexture *rendered_textures[8];
static unsigned rendered_count, cancellations;
static bool t2_dispatch;
static uint32_t rendered_draws[8];
static SDL_GPUGraphicsPipeline *rendered_pipelines[8], *current_pipeline;
static unsigned rendered_draw_count;

SDL_GPUTextureFormat SDLCALL SDL_GetGPUSwapchainTextureFormat(SDL_GPUDevice *device, SDL_Window *window)
{
	assert(device && window);
	return multi_window_test && window == (SDL_Window *)&tokens[16] ?
	    SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM : SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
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
	if (fail_swapchain || window == failing_window)
		return SDL_SetError("swapchain failed");
	*texture = swapchain_missing || window == missing_window ? NULL :
	    (SDL_GPUTexture *)&tokens[window == (SDL_Window *)&tokens[16] ? 17 : 1];
	*width = swapchain_width;
	*height = swapchain_height;
	return true;
}

bool SDLCALL SDL_CancelGPUCommandBuffer(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	++cancellations;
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
	if (multi_window_test) {
		assert(commands && color && count == 1 && !depth && rendered_count < SDL_arraysize(rendered_textures));
		rendered_textures[rendered_count++] = color->texture;
		++passes;
		return (SDL_GPURenderPass *)&tokens[8];
	}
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
	if (t2_dispatch) {
		assert(pass && (pipeline == (SDL_GPUGraphicsPipeline *)&tokens[9] ||
		    pipeline == (SDL_GPUGraphicsPipeline *)&tokens[18]));
		current_pipeline = pipeline;
		return;
	}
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
	if (t2_dispatch) {
		assert(pass && instances == 1 && first == 0 && first_instance == 0 && rendered_draw_count < 8);
		rendered_draws[rendered_draw_count] = count;
		rendered_pipelines[rendered_draw_count++] = current_pipeline;
		return;
	}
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
	assert(vrx_sdlgpu_swapchain_register(backend, (SDL_Window *)&tokens[14], &swapchain));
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
		.depth_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT
	};
	vrx_pipeline_requirements_t requirements = {
		.vertex_buffers = 1, .vertex_storage = 1, .fragment_samplers = 1, .vertex_uniforms = 1
	};
	backend.graphics_pipelines = &pipeline;
	backend.graphics_requirements = &requirements;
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
	requirements.vertex_uniforms = 1u << 4;
	assert(vrx_commands_begin_render(&list, &pass));
	assert(vrx_commands_bind_pipeline(&list, 0));
	assert(vrx_commands_end_render(&list));
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(strstr(SDL_GetError(), "uniform slots") && backend.frame_active && acquisitions == 0);
	requirements.vertex_uniforms = 1;
	requirements.fragment_uniforms = 1u << 4;
	assert(!vrx_sdlgpu_submit_commands(&backend, &list));
	assert(strstr(SDL_GetError(), "uniform slots") && backend.frame_active && acquisitions == 0);
	requirements.fragment_uniforms = 0;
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
		.swapchain = swapchain, .depth = depth, .color_load = VRX_CLEAR, .color_store = VRX_STORE,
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

	vrx_render_pass_desc_t pass = {.swapchain = swapchain, .color_load = VRX_CLEAR, .color_store = VRX_STORE};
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

static void test_multiple_windows(void)
{
	multi_window_test = true;
	for (int scenario = 0; scenario < 5; ++scenario) {
		vrx_sdlgpu_t backend;
		init_backend(&backend);
		vrx_swapchain_handle_t first = swapchain, second;
		backend.frame_active = false;
		assert(vrx_sdlgpu_swapchain_register(&backend, (SDL_Window *)&tokens[16], &second));
		assert(!vrx_sdlgpu_swapchain_register(&backend, (SDL_Window *)&tokens[16], &second));
		vrx_texture_desc_t desc = {32, 16, VRX_TEXTURE_RGBA8_UNORM, VRX_TEXTURE_COLOR_TARGET};
		vrx_texture_handle_t offscreen;
		assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[6], &desc, &offscreen));
		vrx_buffer_desc_t buffer_desc = {64, VRX_BUFFER_VERTEX};
		vrx_buffer_handle_t buffer;
		assert(vrx_sdlgpu_buffer_import(&backend, (SDL_GPUBuffer *)&tokens[3], &buffer_desc, &buffer));
		vrx_texture_handle_t depth = {0};
		if (scenario == 3) {
			vrx_texture_desc_t depth_desc = {64, 32, VRX_TEXTURE_D32_FLOAT, VRX_TEXTURE_DEPTH_TARGET};
			assert(vrx_sdlgpu_texture_import(&backend, (SDL_GPUTexture *)&tokens[7], &depth_desc, &depth));
		}
		backend.frame_active = true;
		vrx_gring_slice_t slice;
		assert(vrx_gring_alloc(&backend.ring, 16, 4, &slice));
		vrx_commands_t list;
		assert(vrx_commands_init(&list, 9, 0));
		assert(vrx_commands_reset(&list, &backend.ring));
		assert(vrx_commands_upload(&list, buffer, 4, slice.byte_offset, 16));
		vrx_render_pass_desc_t first_pass = {.swapchain = first, .color_load = VRX_CLEAR, .color_store = VRX_STORE};
		vrx_render_pass_desc_t offscreen_pass = {.color = offscreen, .color_load = VRX_CLEAR, .color_store = VRX_STORE};
		vrx_render_pass_desc_t second_pass = {
			.swapchain = second, .depth = depth, .color_load = VRX_CLEAR, .color_store = VRX_STORE,
			.depth_load = VRX_CLEAR, .depth_store = VRX_STORE, .clear_depth = 1
		};
		assert(vrx_commands_begin_render(&list, &first_pass) && vrx_commands_end_render(&list));
		assert(vrx_commands_begin_render(&list, &offscreen_pass) && vrx_commands_end_render(&list));
		assert(vrx_commands_begin_render(&list, &second_pass) && vrx_commands_end_render(&list));
		assert(vrx_commands_begin_render(&list, &first_pass) && vrx_commands_end_render(&list));
		rendered_count = 0;
		unsigned acquired_before = swapchain_acquisitions, submitted_before = submissions;
		unsigned cancelled_before = cancellations, copied_before = copies;
		missing_window = scenario == 1 ? (SDL_Window *)&tokens[16] :
		    scenario == 4 ? (SDL_Window *)&tokens[14] : NULL;
		failing_window = scenario == 2 ? (SDL_Window *)&tokens[16] : NULL;
		if (scenario == 2 || scenario == 3) {
			assert(!vrx_sdlgpu_submit_commands(&backend, &list));
			assert(backend.backend_failed == (scenario == 2) && backend.frame_active && rendered_count == 0);
			assert(strstr(SDL_GetError(), scenario == 2 ? "swapchain failed" : "swapchain extent") &&
			    cancellations == cancelled_before);
		} else {
			assert(vrx_sdlgpu_submit_commands(&backend, &list));
			assert(!backend.frame_active && !backend.backend_failed);
			if (scenario == 4) {
				assert(rendered_count == 2 && rendered_textures[0] == (SDL_GPUTexture *)&tokens[6] &&
				    rendered_textures[1] == (SDL_GPUTexture *)&tokens[17]);
			} else {
				assert(rendered_count == (scenario == 0 ? 4u : 3u));
				assert(rendered_textures[0] == (SDL_GPUTexture *)&tokens[1]);
				assert(rendered_textures[1] == (SDL_GPUTexture *)&tokens[6]);
				if (scenario == 0)
					assert(rendered_textures[2] == (SDL_GPUTexture *)&tokens[17]);
				assert(rendered_textures[rendered_count - 1] == (SDL_GPUTexture *)&tokens[1]);
			}
		}
		assert(swapchain_acquisitions == acquired_before + 2 && submissions == submitted_before + 1);
		assert(copies == copied_before + (scenario == 2 || scenario == 3 ? 0u : 1u));
		vrx_commands_fini(&list);
		vrx_sdlgpu_fini(&backend);
	}
	missing_window = NULL;
	failing_window = NULL;
	multi_window_test = false;
}

static void test_packets_across_windows(void)
{
	multi_window_test = true;
	t2_dispatch = true;
	vrx_sdlgpu_t backend;
	init_backend(&backend);
	vrx_swapchain_handle_t first = swapchain, second;
	backend.frame_active = false;
	assert(vrx_sdlgpu_swapchain_register(&backend, (SDL_Window *)&tokens[16], &second));
	backend.frame_active = true;
	vrx_sdlgpu_pipeline_t pipelines[] = {
		{(SDL_GPUGraphicsPipeline *)&tokens[9], SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREFORMAT_INVALID},
		{(SDL_GPUGraphicsPipeline *)&tokens[18], SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTUREFORMAT_INVALID}
	};
	vrx_pipeline_requirements_t requirements[2] = {{0}, {0}};
	backend.graphics_pipelines = pipelines;
	backend.graphics_requirements = requirements;
	backend.graphics_pipeline_count = 2;
	vrx_t2_producer_t producers[2];
	vrx_t2_producer_t *order[] = {&producers[0], &producers[1]};
	for (size_t i = 0; i < 2; ++i) {
		assert(vrx_t2_producer_init(&producers[i], 2, 4, 0));
		assert(vrx_t2_producer_reset(&producers[i], &backend.ring));
	}
	vrx_t2_draw_t draw = {.pass = 22, .pipeline = 1, .key = 5, .count = 20, .instances = 1};
	assert(vrx_t2_producer_draw(&producers[0], &draw));
	draw = (vrx_t2_draw_t){.pass = 11, .pipeline = 0, .key = 8, .count = 10, .instances = 1};
	assert(vrx_t2_producer_draw(&producers[0], &draw));
	draw = (vrx_t2_draw_t){.pass = 11, .pipeline = 0, .key = 1, .count = 11, .instances = 1};
	assert(vrx_t2_producer_draw(&producers[1], &draw));
	draw = (vrx_t2_draw_t){.pass = 22, .pipeline = 1, .key = 2, .count = 21, .instances = 1};
	assert(vrx_t2_producer_draw(&producers[1], &draw));
	vrx_t2_collector_t collector;
	assert(vrx_t2_collector_init(&collector, 4));
	vrx_commands_t commands;
	assert(vrx_commands_init(&commands, 12, 0));
	assert(vrx_commands_reset(&commands, &backend.ring));
	const uint32_t pass_ids[] = {11, 22};
	vrx_render_pass_desc_t pass = {.swapchain = first, .color_load = VRX_CLEAR, .color_store = VRX_STORE};
	assert(vrx_commands_begin_render(&commands, &pass));
	assert(vrx_t2_emit_pass(&collector, &commands, 11, pass_ids, 2, order, 2, requirements, 2));
	assert(vrx_commands_end_render(&commands));
	pass.swapchain = second;
	assert(vrx_commands_begin_render(&commands, &pass));
	assert(vrx_t2_emit_pass(&collector, &commands, 22, pass_ids, 2, order, 2, requirements, 2));
	assert(vrx_commands_end_render(&commands));
	rendered_count = rendered_draw_count = 0;
	assert(vrx_sdlgpu_submit_commands(&backend, &commands));
	assert(rendered_count == 2 && rendered_textures[0] == (SDL_GPUTexture *)&tokens[1] &&
	    rendered_textures[1] == (SDL_GPUTexture *)&tokens[17]);
	assert(rendered_draw_count == 4 && rendered_draws[0] == 11 && rendered_draws[1] == 10 &&
	    rendered_draws[2] == 21 && rendered_draws[3] == 20);
	assert(rendered_pipelines[0] == (SDL_GPUGraphicsPipeline *)&tokens[9] &&
	    rendered_pipelines[1] == (SDL_GPUGraphicsPipeline *)&tokens[9] &&
	    rendered_pipelines[2] == (SDL_GPUGraphicsPipeline *)&tokens[18] &&
	    rendered_pipelines[3] == (SDL_GPUGraphicsPipeline *)&tokens[18]);
	vrx_commands_fini(&commands);
	vrx_t2_collector_fini(&collector);
	for (size_t i = 0; i < 2; ++i)
		vrx_t2_producer_fini(&producers[i]);
	vrx_sdlgpu_fini(&backend);
	t2_dispatch = false;
	multi_window_test = false;
}

int main(void)
{
	test_offscreen_commands();
	test_swapchain_retry();
	test_failures();
	test_multiple_windows();
	test_packets_across_windows();
	return 0;
}
