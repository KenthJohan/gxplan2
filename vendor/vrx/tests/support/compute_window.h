#pragma once
#include "plan_inputs.h"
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

/* Change acquisition and submission outcomes without bypassing the
 * actual copy, its GPU fence or retirement. */
static const vrx_backend_ops_t *table_ops;
static vrx_submission_t         report_partial(const vrx_backend_t *b, const vrx_validated_frame_t *frame)
{
	assert(table_ops->submit(b, frame) == VRX_SUBMITTED);
	return VRX_PARTIAL;
}

static void update_window(vrx_renderer_t *r, vrx_texture_view_t color, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download)
{
	uint32_t            values[7] = {0}, generation[7] = {1, 1, 1, 1, 1, 1, 1};
	uint64_t            stamps[7] = {0};
	vrx_table_desc_t    desc      = {{7, 4, 4}, 7, generation};
	vrx_buffer_handle_t tables[3];
	for (unsigned i = 0; i < 3; ++i)
		assert(vrx_renderer_table(r, &desc, i == 2 ? NULL : values, &tables[i]));
	vrx_backend_state_t *s    = r->backend.state;
	table_ops                 = s->ops;
	vrx_backend_ops_t partial = *table_ops;
	partial.submit            = report_partial;
	for (unsigned step = 1; step <= 10; ++step) {
		unsigned i = (step * 3) % 7;
		stamps[i]  = step;
		values[i]  = step * 11;
		assert(vrx_renderer_begin_graph(r, color));
		vrx_encoder_t      e    = vrx_renderer_encoder(r, 0);
		unsigned           slot = s->slot;
		vrx_table_update_t u    = {.table = tables[slot], .output = 1, .prior = 2, .staging = 3, .first = 2, .count = 7, .page = step == 8 ? 4 : 1, .revision = step, .edited = stamps, .records = values};
		if (step == 2) {
			vrx_table_update_t busy = u;
			busy.table              = tables[0];
			assert(slot == 1 && s->pending[0] && !vrx_graph_update_table(e, &busy));
			assert(vrx_renderer_cancel(r));
			assert(vrx_renderer_begin_graph(r, color));
			e = vrx_renderer_encoder(r, 0);
		}
		uint64_t baseline;
		assert(vrx_registry_baseline(r->backend.resources, u.table, &baseline));
		if (step == 5)
			assert(baseline == 1);
		if (step == 6)
			assert(baseline == 0);
		if (step == 7)
			assert(baseline == UINT64_MAX);
		assert(vrx_graph_update_table(e, &u));
		if (step == 2) {
			no_image = true;
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .color = {.output = 5, .clear = {0, 0, 1, 1}}}));
			assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 5));
			assert(!vrx_renderer_end(r) && vrx_renderer_stats(r).outcome == VRX_FRAME_SKIPPED);
			no_image = false;
			continue;
		}
		if (step == 3) {
			assert(vrx_renderer_compile(r));
			assert(vrx_renderer_cancel(r));
			continue;
		}
		assert(vrx_renderer_compile(r) && vrx_renderer_compile(r));
		if (step == 4)
			s->ops = &partial;
		assert(vrx_renderer_submit(r) == (step != 4));
		s->ops = table_ops;
		if (step >= 5)
			check_bytes(r, device, download, (vrx_buffer_slice_t){u.table, 0, sizeof values}, values);
	}
	for (unsigned i = 0; i < 3; ++i)
		assert(vrx_renderer_release_buffer(r, tables[i]));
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
	assert(vrx_renderer_table(r, &(vrx_table_desc_t){{7, 4, 4}, 1, (uint32_t[]){1}}, &exported, &dst));
	assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){4, VRX_BUFFER_COMPUTE, VRX_MEMORY_GPU, NULL}, &counter, &effect));
	vrx_texture_view_t   color          = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_buffer_slice_t   exported_bytes = {dst, 0, 4}, counter_bytes = {effect, 0, 4};
	vrx_backend_state_t *state = r->backend.state;
	update_window(r, color, device, download);
	for (unsigned i = 0; i < 8; ++i) {
		bool compute_only = i % 4 == 2, copy_only = i % 4 == 3, windowed = !compute_only && !copy_only;
		no_image      = i % 4 != 1;
		unsigned slot = state->slot, before = acquisitions;
		assert(vrx_renderer_begin_graph(r, color));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		if (!compute_only) {
			assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){src, 0, sizeof(seed)}, VRX_IMPORTED_INITIALIZED));
			assert(vrx_graph_table(e, 2, dst, VRX_PRODUCED));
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
	/* The second choice keeps only the observable in-place dispatch. */
	vrx_version_t versions[]        = {plan_buffer(3, 3, 4, VRX_IMPORTED_INITIALIZED), plan_buffer(4, 3, 4, VRX_PRODUCED), plan_image(5, 5, VRX_PRODUCED)};
	versions[1].previous            = 3;
	const vrx_access_t       uses[] = {plan_device(4, false, VRX_WRITE), plan_device(3, false, VRX_READ)};
	const vrx_attachment_t   output = plan_color(0, 5);
	const vrx_render_group_t render = {.attachments = &output, .attachment_count = 1};
	const vrx_work_t         work[] = {
    {.id = 2, .kind = VRX_WORK_COMPUTE, .observable = true, .accesses = uses, .access_count = 2},
    {.id = 3, .render = &render}};
	const vrx_logical_phase_t phase     = {1, VRX_PHASE_STRICT, &work[1].id, 1};
	const vrx_logical_pass_t  pass      = {1, &phase, 1};
	const vrx_root_t          present   = {VRX_ROOT_PRESENT, 5};
	const vrx_root_set_t      choices[] = {{&present, 1}, {0}};
	vrx_execution_plan_t     *plan      = vrx_plan_compile(&(vrx_graph_definition_t){
	         .versions = versions, .version_count = 3, .work = work, .work_count = 2, .passes = &pass, .pass_count = 1, .choices = choices, .choice_count = 2});
	assert(plan);
	for (unsigned i = 0; i < 8; ++i) {
		bool windowed = i % 4 != 2;
		no_image      = !(i % 4);
		unsigned slot = state->slot, before = acquisitions;
		assert(vrx_renderer_begin_plan(r, plan, !windowed, color));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		assert(vrx_graph_buffer(e, 3, counter_bytes, VRX_IMPORTED_INITIALIZED));
		assert(vrx_plan_dispatch(e, 2, (vrx_dispatch_t){h, {1, 1, 1}}));
		assert(vrx_renderer_end(r) == !no_image);
		vrx_renderer_stats_t stats = vrx_renderer_stats(r);
		assert(stats.compile.live_groups == 1u + windowed && !stats.compile.emitted_draws);
		assert(stats.outcome == (no_image ? VRX_FRAME_SKIPPED : VRX_FRAME_SUBMITTED));
		assert(acquisitions == before + windowed && state->pending[slot] && state->slot == (slot + 1) % VRX_FRAMES_IN_FLIGHT);
		assert(state->compute.pool.counts[slot] == !no_image);
		counter += !no_image;
		check_bytes(r, device, download, counter_bytes, &counter);
	}
	vrx_plan_release(plan);
	no_image = false;

	/* All commands must validate before culling, even when the sole
	 * dispatch has no observable effect and the choice has no roots. */
	vrx_work_t dead = work[0];
	dead.observable = false;
	plan            = vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = 2, .work = &dead, .work_count = 1, .choices = choices + 1, .choice_count = 1});
	assert(plan);
	enum { MISSING,
		DUPLICATE,
		BAD_SIZE,
		VALID,
		STALE };
	for (unsigned i = 0; i <= STALE; ++i) {
		if (i == STALE)
			assert(vrx_renderer_release_compute(r, h));
		assert(vrx_renderer_begin_plan(r, plan, 0, (vrx_texture_view_t){0}));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		assert(vrx_graph_buffer(e, 3, counter_bytes, VRX_IMPORTED_INITIALIZED));
		vrx_dispatch_t d = {h, {1, i != BAD_SIZE, 1}};
		if (i != MISSING)
			assert(vrx_plan_dispatch(e, 2, d));
		if (i == DUPLICATE)
			assert(vrx_plan_dispatch(e, 2, d));
		assert(vrx_renderer_compile(r) == (i == VALID));
		assert(vrx_renderer_cancel(r));
	}
	vrx_plan_release(plan);
	if (!device)
		test_images_fini(&images);
	assert(vrx_renderer_destroy(r));
}
