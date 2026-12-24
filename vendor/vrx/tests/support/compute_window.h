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
	vrx_texture_view_t   color          = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_buffer_slice_t   exported_bytes = {dst, 0, 4}, counter_bytes = {effect, 0, 4};
	vrx_backend_state_t *state = r->backend.state;
	for (unsigned i = 0; i < 8; ++i) {
		bool compute_only = i % 4 == 2, copy_only = i % 4 == 3, windowed = !compute_only && !copy_only;
		no_image           = i % 4 != 1;
		unsigned      slot = state->slot, before = acquisitions;
		vrx_encoder_t e = vrx_graph_begin(r, color);
		if (!compute_only) {
			assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){src, 0, sizeof(seed)}, VRX_IMPORTED_INITIALIZED));
			assert(vrx_graph_buffer(e, 2, exported_bytes, VRX_PRODUCED));
			assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 2, .read = {i * 4, 4}}));
			assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 2));
		}
		if (!copy_only) {
			assert(vrx_graph_buffer(e, 3, counter_bytes, VRX_IMPORTED_INITIALIZED));
			assert(vrx_graph_replace(e, 4, 3));
			assert(vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = 2, .pipeline = h, .groups = {1, 1, 1}, .writes = {4}, .prior = {3}, .observable = true}));
		}
		if (windowed) {
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 3, .color = {.output = 5, .clear = {0, 0, 1, 1}}}));
			assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 5));
		}
		assert(!state->pending[slot] && !state->compute.pool.counts[slot]);
		bool skip    = windowed && no_image;
		bool success = vrx_renderer_end(r);
		if (success == skip)
			fprintf(stderr, "%s frame %u outcome %u acquisitions %u, %s %s\n", device ? "SDL" : "Vulkan", i, vrx_renderer_stats(r).outcome, acquisitions, SDL_GetError(), vrx_logical_error());
		assert(success == !skip);
		vrx_compile_stats_t plan = vrx_renderer_stats(r).compile;
		assert(plan.declared_groups == (windowed ? 3u : 1u) && plan.live_groups == plan.declared_groups);
		assert(vrx_renderer_stats(r).outcome == (skip ? VRX_FRAME_SKIPPED : VRX_FRAME_SUBMITTED));
		assert(acquisitions == before + windowed && state->pending[slot] && state->slot == (slot + 1) % VRX_FRAMES_IN_FLIGHT);
		assert(state->compute.pool.counts[slot] == (!skip && !copy_only));
		if (!skip && !compute_only)
			exported = seed[i];
		if (!skip && !copy_only)
			++counter;
		check_bytes(r, device, download, exported_bytes, &exported);
		check_bytes(r, device, download, counter_bytes, &counter);
	}
	no_image = false;
	assert(vrx_renderer_release_compute(r, h));
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(r));
}
