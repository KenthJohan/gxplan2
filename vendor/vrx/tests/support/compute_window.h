#pragma once
#include <stdio.h>
/* Inject only the result of acquisition. Commands, fences, storage and
 * the successful presentation control run on the native devices. */
static bool                                              no_image;
static unsigned                                          acquisitions;
extern __typeof__(SDL_WaitAndAcquireGPUSwapchainTexture) __real_SDL_WaitAndAcquireGPUSwapchainTexture;
extern __typeof__(vkAcquireNextImageKHR)                 __real_vkAcquireNextImageKHR;

bool SDLCALL __wrap_SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *cmd, SDL_Window *window,
SDL_GPUTexture **image, Uint32 *width, Uint32 *height)
{
	++acquisitions;
	if (!no_image)
		return __real_SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, image, width, height);
	*image = NULL;
	return true;
}

VkResult __wrap_vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR chain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t *index)
{
	++acquisitions;
	return no_image ? VK_ERROR_OUT_OF_DATE_KHR : __real_vkAcquireNextImageKHR(device, chain, timeout, semaphore, fence, index);
}

static void compute_window(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUTransferBuffer *download, vrx_compile_mode_t mode)
{
	static const uint32_t increment[] =
#include "increment_spv.h"
	;
	vrx_renderer_t *r = device ? vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.device = device, .window = window, .renderer.mode = mode}) :
	                             vrx_vulkan_create(&(vrx_vulkan_desc_t){.window = window, .debug = true, .renderer.mode = mode});
	assert(r);
	if (!device)
		test_images_init(&images, *vrx_vulkan_context(r));
	vrx_compute_handle_t h;
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){increment, sizeof(increment), 0, 1}, &h));
	const uint32_t      seed[]   = {91, 92, 93, 94, 95, 96, 97, 98};
	uint32_t            exported = 17, counter = 31;
	vrx_buffer_handle_t src, dst, effect;
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){sizeof(seed), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, seed, &src));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){4, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, &exported, &dst));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){4, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, &counter, &effect));
	vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_version_t      v[]   = {
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {src, 0, sizeof(seed)}}},
    {.id = 2, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {dst, 0, 4}}},
    {.id = 3, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {effect, 0, 4}}},
    {.id = 4, .previous = 3, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {effect, 0, 4}}},
    {.id = 5, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}}};
	vrx_root_t           roots[] = {{VRX_ROOT_EXPORT, 2}, {VRX_ROOT_PRESENT, 5}};
	vrx_work_id_t        render  = 3;
	vrx_logical_phase_t  phase   = {1, 0, &render, 1};
	vrx_attachment_t     a       = {.view = color, .output = 5, .clear = {0, 0, 1, 1}};
	vrx_backend_state_t *state   = r->backend.state;
	for (unsigned i = 0; i < 8; ++i) {
		bool compute_only = i % 4 == 2, copy_only = i % 4 == 3, windowed = !compute_only && !copy_only;
		no_image        = i % 4 != 1;
		unsigned   slot = state->slot, before = acquisitions;
		vrx_work_t work[]           = {copy_work(1, (vrx_access_t[]){transfer(1, VRX_READ, i * 4, 4), transfer(2, VRX_WRITE, 0, 4)}),
		          dispatch_work(2, &(vrx_dispatch_t){h, {1, 1, 1}}, (vrx_access_t[]){compute_access(4, VRX_WRITE, 0, 4), compute_access(3, VRX_READ, 0, 4)}),
		          {.id = render, .render = &(vrx_render_group_t){&a, 1, NULL, 0}}};
		work[1].observable          = true;
		unsigned           versions = windowed ? 5 : compute_only ? 4 :
		                                                            2;
		vrx_logical_desc_t desc     = {
		    .versions      = v,
		    .version_count = versions,
		    .work          = work + compute_only,
		    .work_count    = windowed ? 3 : 1,
		    .roots         = roots,
		    .root_count    = windowed ? 2 : !compute_only,
		    .passes        = &(vrx_logical_pass_t){1, &phase, 1},
		    .pass_count    = windowed};
		assert(vrx_renderer_begin_graph(r, &desc));
		assert(!state->pending[slot] && !state->compute.pool.counts[slot]);
		bool skip    = windowed && no_image;
		bool success = vrx_renderer_end(r);
		if (success == skip)
			fprintf(stderr, "%s frame %u outcome %u acquisitions %u, %s %s\n", device ? "SDL" : "Vulkan", i, vrx_renderer_stats(r).outcome, acquisitions, SDL_GetError(), vrx_logical_error());
		assert(success == !skip);
		assert(vrx_renderer_stats(r).outcome == (skip ? VRX_FRAME_SKIPPED : VRX_FRAME_SUBMITTED));
		assert(acquisitions == before + windowed && state->pending[slot] && state->slot == (slot + 1) % VRX_FRAMES_IN_FLIGHT);
		assert(state->compute.pool.counts[slot] == (!skip && !copy_only));
		if (!skip && !compute_only)
			exported = seed[i];
		if (!skip && !copy_only)
			++counter;
		check_bytes(r, device, download, v[1].extent.buffer, &exported);
		check_bytes(r, device, download, v[3].extent.buffer, &counter);
	}
	no_image = false;
	assert(vrx_renderer_release_compute(r, h));
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(r));
}
