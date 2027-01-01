/* Exercise real Vulkan objects, replacing only individual driver outcomes. */
#include "../src/rendering/backend/vulkan/internal.h"
#include "../src/rendering/resources/transient.h"
#include "plan_inputs.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>

static const uint32_t vertex[] =
#include "array_spv.h"
;
static const uint32_t fragment[] =
#include "plain_spv.h"
;
static const VkVertexInputAttributeDescription attribute = {.format = VK_FORMAT_R32G32_SFLOAT};
static const vrx_vulkan_pipeline_desc_t        pipeline  = {
        .vertex          = vertex,
        .vertex_bytes    = sizeof(vertex),
        .fragment        = fragment,
        .fragment_bytes  = sizeof(fragment),
        .attributes      = &attribute,
        .attribute_count = 1,
        .stride          = 8};
static const float             vertices[] = {0, 0, 1, 0, 2, 0};
static const vrx_buffer_desc_t desc       = {sizeof(vertices), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL};
static const vrx_phase_desc_t  phase      = {VRX_PHASE_STRICT};
static const vrx_pass_desc_t   pass       = {.phases = &phase, .phase_count = 1};
static const vrx_frame_desc_t  frame      = {&pass, 1};

static enum { NORMAL,
	SKIP,
	ACQUIRE_FAIL,
	PRESENT_FAIL,
	SUBMIT_FAIL,
	WAIT_FAIL,
	IDLE_FAIL,
	SLOT_FAIL } fault;
static unsigned destroyed, chains, presents;

static uint32_t selected, attempts;
VkResult        __real_vkAllocateMemory(VkDevice, const VkMemoryAllocateInfo *, const VkAllocationCallbacks *, VkDeviceMemory *);
VkResult        __wrap_vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo *info, const VkAllocationCallbacks *allocator, VkDeviceMemory *memory)
{
	if (device)
		return __real_vkAllocateMemory(device, info, allocator, memory);
	assert(info->allocationSize == 4096);
	selected = info->memoryTypeIndex;
	++attempts;
	return VK_ERROR_OUT_OF_DEVICE_MEMORY;
}

static void memory_selection(void)
{
	const VkMemoryPropertyFlags host         = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	const VkMemoryPropertyFlags cached       = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
	vkx_t                       mock         = {0};
	mock.memory.memoryTypeCount              = 3;
	mock.memory.memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | cached;
	mock.memory.memoryTypes[1].propertyFlags = host;
	mock.memory.memoryTypes[2].propertyFlags = host | cached;
	VkMemoryRequirements requirements        = {.size = 4096, .memoryTypeBits = 7};
	VkDeviceMemory       memory;
	/* Fail the chosen allocation. Retrying another type would hide the error. */
	assert(!vkx_memory(&mock, requirements, host, cached, &memory));
	assert(attempts == 1 && selected == 2);
	assert(!vkx_memory(&mock, requirements, host, 0, &memory));
	assert(attempts == 2 && selected == 1);
	requirements.memoryTypeBits = 3;
	assert(!vkx_memory(&mock, requirements, host, cached, &memory));
	assert(attempts == 3 && selected == 1);
	requirements.memoryTypeBits = 1;
	assert(!vkx_memory(&mock, requirements, host, cached, &memory));
	assert(attempts == 3);
	SDL_ClearError();
}

VkResult __real_vkAcquireNextImageKHR(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t *);
VkResult __wrap_vkAcquireNextImageKHR(VkDevice d, VkSwapchainKHR c, uint64_t timeout, VkSemaphore s, VkFence f, uint32_t *index)
{
	if (fault == SKIP)
		return VK_ERROR_OUT_OF_DATE_KHR;
	if (fault == ACQUIRE_FAIL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	return __real_vkAcquireNextImageKHR(d, c, timeout, s, f, index);
}

VkResult __real_vkCreateSwapchainKHR(VkDevice, const VkSwapchainCreateInfoKHR *, const VkAllocationCallbacks *, VkSwapchainKHR *);
VkResult __wrap_vkCreateSwapchainKHR(VkDevice d, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *a, VkSwapchainKHR *out)
{
	++chains;
	return __real_vkCreateSwapchainKHR(d, info, a, out);
}

VkResult __real_vkQueuePresentKHR(VkQueue, const VkPresentInfoKHR *);
VkResult __wrap_vkQueuePresentKHR(VkQueue q, const VkPresentInfoKHR *info)
{
	++presents;
	if (fault == PRESENT_FAIL) {
		fault = NORMAL;
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	return __real_vkQueuePresentKHR(q, info);
}

VkResult __real_vkQueueSubmit(VkQueue, uint32_t, const VkSubmitInfo *, VkFence);
VkResult __wrap_vkQueueSubmit(VkQueue q, uint32_t n, const VkSubmitInfo *info, VkFence f)
{
	if (fault == SUBMIT_FAIL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	if (fault == SKIP)
		assert(n == 1 && f && !info->waitSemaphoreCount && !info->signalSemaphoreCount);
	return __real_vkQueueSubmit(q, n, info, f);
}

VkResult __real_vkWaitForFences(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t);
VkResult __wrap_vkWaitForFences(VkDevice d, uint32_t n, const VkFence *f, VkBool32 all, uint64_t timeout)
{
	if (fault == WAIT_FAIL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	return __real_vkWaitForFences(d, n, f, all, timeout);
}

VkResult __real_vkQueueWaitIdle(VkQueue);
VkResult __wrap_vkQueueWaitIdle(VkQueue q)
{
	return fault == IDLE_FAIL ? VK_ERROR_OUT_OF_HOST_MEMORY : __real_vkQueueWaitIdle(q);
}

VkResult __real_vkCreateFence(VkDevice, const VkFenceCreateInfo *, const VkAllocationCallbacks *, VkFence *);
VkResult __wrap_vkCreateFence(VkDevice d, const VkFenceCreateInfo *info, const VkAllocationCallbacks *a, VkFence *out)
{
	static unsigned calls;
	if (fault == SLOT_FAIL && ++calls == 3)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	return __real_vkCreateFence(d, info, a, out);
}

void __real_vkDestroyPipeline(VkDevice, VkPipeline, const VkAllocationCallbacks *);
void __wrap_vkDestroyPipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a)
{
	++destroyed;
	__real_vkDestroyPipeline(d, p, a);
}

static vrx_gcmd_array_t array(vrx_buffer_handle_t buffer)
{
	return (vrx_gcmd_array_t){.geometry = {.vertices = {buffer, 0, sizeof(vertices)}, .vertex_stride = 8, .count = 3}, .instance_count = 2, .model_matrix = {[5] = 1}};
}

static void record_released(vrx_renderer_t *r)
{
	vrx_render_draw_t          draw = {0};
	vrx_buffer_handle_t        h;
	vrx_vulkan_pipeline_desc_t invalid = pipeline;
	invalid.instances                  = (vrx_layout_t){1, 64, 3};
	assert(!vrx_vulkan_pipeline(r, &invalid, &draw.pipeline));
	assert(vrx_vulkan_pipeline(r, &pipeline, &draw.pipeline));
	assert(vrx_vulkan_material(r, &(vrx_vulkan_material_t){0}, &draw.material));
	assert(vrx_renderer_buffer(r, &desc, vertices, &h));
	assert(vrx_renderer_begin(r, &frame));
	vrx_encoder_t    e   = vrx_renderer_encoder(r, 0);
	vrx_gcmd_array_t cmd = array(h);
	assert(vrx_render_array(e, draw, &cmd));
	assert(vrx_renderer_release_buffer(r, h) && !vrx_render_array(e, draw, &cmd));
	assert(vrx_renderer_release_material(r, draw.material));
	assert(vrx_renderer_release_pipeline(r, draw.pipeline));
	assert(vrx_renderer_compile(r));
}

static void presentation(void)
{
	SDL_Window *window = SDL_CreateWindow("VRX Vulkan lifetime", 128, 96, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
	assert(window);
	vrx_renderer_t *r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.window = window, .debug = true});
	assert(r && vrx_renderer_capabilities(r).presentation);
	record_released(r);
	fault = ACQUIRE_FAIL;
	assert(!vrx_renderer_submit(r) && destroyed == 1 && !presents);
	fault = NORMAL;
	record_released(r);
	fault = SKIP;
	assert(vrx_renderer_submit(r) && destroyed == 2 && !presents);
	assert(r->backend.state->pending[0] && r->backend.state->slot == 1);
	fault = NORMAL;
	record_released(r);
	fault = PRESENT_FAIL;
	assert(!vrx_renderer_submit(r) && destroyed == 2 && presents == 1 && chains == 2);
	assert(r->backend.state->pending[1] && r->backend.state->slot == 2);
	fault = NORMAL;
	for (unsigned i = 0; i < 2; ++i) {
		assert(vrx_renderer_begin(r, &frame) && vrx_renderer_end(r));
		assert(destroyed == 2);
	}
	fault = WAIT_FAIL;
	assert(!vrx_renderer_begin(r, &frame) && destroyed == 2);
	fault = NORMAL;
	assert(vrx_renderer_begin(r, &frame) && destroyed == 3);
	assert(vrx_renderer_cancel(r));
	unsigned previous = chains;
	assert(SDL_SetWindowSize(window, 192, 160) && SDL_SyncWindow(window));
	SDL_PumpEvents();
	for (unsigned i = 0; i < 8; i++) {
		assert(vrx_renderer_begin(r, &frame) && vrx_renderer_end(r));
	}
	assert(chains > previous && presents >= 10);
	record_released(r);
	fault = SUBMIT_FAIL;
	assert(!vrx_renderer_submit(r) && !vrx_renderer_begin(r, &frame));
	/* Recovery must wait on the abandoned acquire only once. */
	assert(!vrx_renderer_destroy(r) && destroyed == 3);
	fault = IDLE_FAIL;
	assert(!vrx_renderer_destroy(r));
	fault = NORMAL;
	assert(vrx_renderer_destroy(r) && destroyed == 4);
	SDL_DestroyWindow(window);
}

static void window_recovery(void)
{
	SDL_Window *a = SDL_CreateWindow("VRX A", 128, 96, SDL_WINDOW_VULKAN);
	SDL_Window *b = SDL_CreateWindow("VRX B", 128, 96, SDL_WINDOW_VULKAN);
	assert(a && b);
	vrx_renderer_t *r        = vrx_vulkan_create(&(vrx_vulkan_desc_t){.window = a, .debug = true});
	vrx_pass_desc_t passes[] = {pass, {.id = 1}};
	assert(r && vrx_vulkan_register_window(r, b, &passes[1].target));
	vrx_frame_desc_t both  = {passes, 2};
	vkx_t           *s     = (vkx_t *)r->backend.state;
	unsigned         prior = presents;
	// A failing first present still leaves B queued and the shared slot fenced.
	assert(vrx_renderer_begin(r, &both) && vrx_renderer_compile(r));
	fault = PRESENT_FAIL;
	assert(!vrx_renderer_submit(r) && presents == prior + 2 && r->backend.state->pending[0]);
	assert(vrx_renderer_begin(r, &both) && vrx_renderer_end(r) && presents == prior + 4);
	assert(vrx_renderer_begin(r, &both) && vrx_renderer_compile(r));
	fault = SUBMIT_FAIL;
	assert(!vrx_renderer_submit(r) && s->unconsumed_count == 2);
	assert(!vrx_renderer_destroy(r) && s->unconsumed_count == 2);
	fault = IDLE_FAIL;
	assert(!vrx_renderer_destroy(r) && !s->unconsumed_count);
	fault = NORMAL;
	assert(vrx_renderer_destroy(r));
	SDL_DestroyWindow(b);
	SDL_DestroyWindow(a);
}

/* Actual images share memory only inside one frame. A failed present
 * keeps those images in flight but must never publish an export. */
static void transient_recovery(void)
{
	SDL_Window *window = SDL_CreateWindow("VRX transient lifetime", 128, 96, SDL_WINDOW_VULKAN);
	assert(window);
	vrx_renderer_t *r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.window = window, .debug = true});
	assert(r);
	vkx_t                 *s        = (vkx_t *)r->backend.state;
	bool                   bgra     = s->format.format == VK_FORMAT_B8G8R8A8_UNORM;
	const vrx_transient_t  owned[]  = {{1, 64, 64, bgra}, {2, 64, 64, bgra}};
	const vrx_version_t    v[]      = {plan_image(1, 1, VRX_PRODUCED), plan_image(2, 2, VRX_PRODUCED), plan_image(3, 3, VRX_PRODUCED)};
	const vrx_attachment_t colors[] = {plan_color(0, 1), plan_color(0, 2), plan_color(0, 3)};
	vrx_render_group_t     render[3];
	vrx_work_t             work[3];
	for (unsigned i = 0; i < 3; i++) {
		render[i] = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		work[i]   = (vrx_work_t){.id = i + 1, .render = render + i, .observable = i == 0};
	}
	const vrx_logical_phase_t groups    = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){1, 2, 3}, 3};
	const vrx_logical_pass_t  pass_desc = {1, &groups, 1};
	const vrx_root_t          roots[]   = {{VRX_ROOT_EXPORT, 2}, {VRX_ROOT_PRESENT, 3}};
	const vrx_root_set_t      choices[] = {{roots, 1}, {roots, 2}};
	vrx_execution_plan_t     *plan      = vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 3, .passes = &pass_desc, .pass_count = 1, .work = work, .work_count = 3, .choices = choices, .choice_count = 2, .transients = owned, .transient_count = 2});
	assert(plan);
	vrx_texture_view_t view       = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	unsigned           prior      = presents;
	const int          outcomes[] = {PRESENT_FAIL, NORMAL, NORMAL, SUBMIT_FAIL};
	vrx_output_t       keys[4];
	for (unsigned i = 0; i < 4; i++) {
		unsigned               slot = s->base.slot;
		vrx_transient_frame_t *held = vrx_registry_transients(r->backend.resources, slot);
		if (i == 3) {
			fault = WAIT_FAIL;
			assert(!vrx_renderer_begin_plan(r, plan, 0, view) && held->count == 2 && s->base.pending[slot]);
		}
		fault = NORMAL;
		assert(vrx_renderer_begin_plan(r, plan, i == 0, view));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		assert(!held->count);
		keys[i] = vrx_plan_output(e, 2);
		assert(vrx_plan_resize(e, 1, 32, 32) && vrx_plan_resize(e, 2, 32, 32));
		assert(vrx_renderer_compile(r) && r->commands.stats.transient.aliases == 1);
		if (!i) {
			assert(vrx_renderer_cancel(r) && !held->count);
			assert(vrx_renderer_begin_plan(r, plan, 1, view));
			e = vrx_renderer_encoder(r, 0);
			assert(!vrx_vulkan_output(keys[i]).image);
			keys[i] = vrx_plan_output(e, 2);
			assert(vrx_renderer_compile(r));
		}
		fault   = outcomes[i];
		bool ok = fault == NORMAL;
		assert(vrx_renderer_submit(r) == ok && held->count == 2 && presents == prior + 1);
		assert(!!vrx_vulkan_output(keys[i]).image == ok);
	}
	assert(vrx_vulkan_output(keys[1]).image != vrx_vulkan_output(keys[2]).image);
	vrx_plan_release(plan);
	fault = IDLE_FAIL;
	assert(!vrx_renderer_destroy(r) && vrx_registry_transients(r->backend.resources, 0)->count == 2);
	fault = NORMAL;
	assert(vrx_renderer_destroy(r));
	SDL_DestroyWindow(window);
}

static void explicit_frames(vrx_renderer_t *owner)
{
	vrx_backend_t     b;
	vrx_vulkan_desc_t d = {.context = *vrx_vulkan_context(owner), .renderer.limits = {1024, 256, 256, 512, 16}};
	assert(vrx_vulkan_init(&b, &d));
	assert(vrx_vulkan_backend_context(&b)->target.view == d.context.target.view);
	vrx_vulkan_pipeline_t p;
	assert(vrx_vulkan_build_pipeline(&b, &pipeline, &p));
	vrx_vulkan_material_t material = {0};
	*vrx_vulkan_views(&b)          = (vrx_vulkan_views_t){&p, 1, &material, 1};
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 2, 512}));
	vrx_t2cmd_list_t    list = {0};
	vrx_buffer_handle_t original;
	assert(vrx_renderer_buffer(owner, &desc, vertices, &original));
	vkx_buffer_t       *v = vrx_registry_native(owner->backend.resources, original);
	vrx_buffer_handle_t imported;
	assert(vrx_vulkan_backend_import_buffer(&b, v->handle, &desc, &imported));
	for (unsigned i = 0; i < 6; i++) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin(&f, b.resources, &b.ring, &frame));
		vrx_gcmd_array_t cmd = array(imported);
		assert(vrx_encoder_array(vrx_frame_encoder(&f, 0), (vrx_draw_t){0}, &cmd));
		assert(vrx_frame_compile(&f, &list, i % 2 ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED, NULL));
		if (!i) {
			/* Test native input checks while retaining the frozen plan for retry. */
			p.stride = 12;
			assert(!vrx_backend_submit(&b, &list) && b.ring.mapped_base);
			p.stride    = 8;
			p.instances = (vrx_layout_t){1, 64, 64};
			assert(!vrx_backend_submit(&b, &list) && b.ring.mapped_base);
			p.instances = (vrx_layout_t){0};
			p.samplers  = 1;
			assert(!vrx_backend_submit(&b, &list) && b.ring.mapped_base);
			p.samplers             = 0;
			vrx_t2cmd_list_t stale = list;
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL));
			assert(!vrx_backend_submit(&b, &stale));
		}
		if (i == 5)
			assert(vrx_buffer_release(b.resources, imported));
		assert(vrx_backend_submit(&b, &list));
	}
	fault = WAIT_FAIL;
	assert(!vrx_backend_fini(&b));
	fault = NORMAL;
	assert(vrx_backend_fini(&b));
	vkDestroyPipeline(d.context.gpu.device, p.pipeline, NULL);
	vrx_frame_fini(&f);
	vrx_t2cmd_list_fini(&list);
	/* Re-import after the first registry and all its submissions are gone. */
	assert(vrx_vulkan_import_buffer(owner, v->handle, &desc, &imported));
	assert(vrx_renderer_release_buffer(owner, imported));
	assert(vrx_renderer_release_buffer(owner, original));
}

static void recovery(void)
{
	vrx_vulkan_desc_t d     = {.context.target.extent = {64, 64}, .debug = true};
	vrx_renderer_t   *owner = vrx_vulkan_create(&d);
	assert(owner);
	d.context = *vrx_vulkan_context(owner);
	fault     = SLOT_FAIL;
	assert(!vrx_vulkan_create(&d));
	fault = NORMAL;
	explicit_frames(owner);
	vrx_renderer_t *r = vrx_vulkan_create(&d);
	assert(r);
	record_released(r);
	unsigned before = destroyed;
	fault           = SUBMIT_FAIL;
	assert(!vrx_renderer_submit(r) && !vrx_renderer_begin(r, &frame) && destroyed == before);
	fault = IDLE_FAIL;
	assert(!vrx_renderer_destroy(r) && destroyed == before);
	fault = NORMAL;
	assert(vrx_renderer_destroy(r) && destroyed == before + 1);
	vrx_buffer_handle_t h = {0};
	fault                 = WAIT_FAIL;
	assert(!vrx_renderer_buffer(owner, &desc, vertices, &h) && !h.id);
	assert(!vrx_renderer_begin(owner, &frame));
	fault = IDLE_FAIL;
	assert(!vrx_renderer_destroy(owner));
	fault = NORMAL;
	assert(vrx_renderer_destroy(owner));
}

int main(void)
{
	assert(SDL_Init(SDL_INIT_VIDEO));
	memory_selection();
	presentation();
	recovery();
	transient_recovery();
	window_recovery();
	printf("Vulkan lifetime and recovery passed (%u swapchains, %u present calls)\n", chains, presents);
	SDL_Quit();
}
