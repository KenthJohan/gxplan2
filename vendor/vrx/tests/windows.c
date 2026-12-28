/* Compare presented X11 client pixels. Swapchain images stay write-only. */
#include <vrx.h>
#include <vrx/vrx_vulkan.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <X11/Xutil.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "corruption.h"

enum { A = 241,
	B    = 3 };
typedef struct {
	vrx_renderer_t       *r;
	vrx_pipeline_handle_t pipeline;
	vrx_material_handle_t material;
	vrx_geometry_t        mesh;
} scene_t;

typedef struct {
	unsigned pass, sequence;
} draw_t;

static const uint32_t vertex[] =
#include "windows_vert.h"
;
static const uint32_t fragment[] =
#include "windows_frag.h"
;
static const vrx_layout_t colors = {1, 16, 16};

static const draw_t           shuffled[] = {{B, 30}, {A, 20}, {B, 10}, {A, 10}, {B, 20}};
static const draw_t           sorted[]   = {{A, 10}, {A, 20}, {B, 10}, {B, 20}, {B, 30}};
static const vrx_phase_desc_t strict     = {VRX_PHASE_STRICT};
static unsigned               acquisitions, fail_acquire, skip_acquire;
static bool                   fail_idle;

extern __typeof__(SDL_WaitAndAcquireGPUSwapchainTexture) __real_SDL_WaitAndAcquireGPUSwapchainTexture;
extern __typeof__(vkAcquireNextImageKHR)                 __real_vkAcquireNextImageKHR;
extern __typeof__(SDL_WaitForGPUIdle)                    __real_SDL_WaitForGPUIdle;
extern __typeof__(vkQueueWaitIdle)                       __real_vkQueueWaitIdle;

bool SDLCALL __wrap_SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *cmd, SDL_Window *window,
SDL_GPUTexture **image, Uint32 *width, Uint32 *height)
{
	if (++acquisitions == fail_acquire)
		return SDL_SetError("Injected acquisition failure");
	if (acquisitions == skip_acquire) {
		*image = NULL;
		return true;
	}
	return __real_SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, image, width, height);
}

VkResult __wrap_vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR chain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t *index)
{
	if (++acquisitions == fail_acquire)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	if (acquisitions == skip_acquire)
		return VK_ERROR_OUT_OF_DATE_KHR;
	return __real_vkAcquireNextImageKHR(device, chain, timeout, semaphore, fence, index);
}

bool SDLCALL __wrap_SDL_WaitForGPUIdle(SDL_GPUDevice *device)
{
	return !fail_idle && __real_SDL_WaitForGPUIdle(device);
}

VkResult __wrap_vkQueueWaitIdle(VkQueue queue)
{
	return fail_idle ? VK_ERROR_OUT_OF_HOST_MEMORY : __real_vkQueueWaitIdle(queue);
}

static SDL_Window *open_window(bool b)
{
	SDL_Window *w = SDL_CreateWindow(b ? "VRX B" : "VRX A", b ? 128 : 160, b ? 96 : 128, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
	assert(w && SDL_SetWindowPosition(w, b ? 400 : 100, 160) && SDL_SyncWindow(w));
	SDL_PumpEvents();
	return w;
}

static void minimize(SDL_Window *w, bool minimized)
{
	if (minimized)
		assert(SDL_MinimizeWindow(w));
	else
		assert(SDL_RestoreWindow(w) && SDL_ShowWindow(w));
	// Window managers can deliver minimize and unmap as separate events.
	Uint64 deadline = SDL_GetTicks() + 3000;
	for (;;) {
		SDL_PumpEvents();
		SDL_WindowFlags flags = SDL_GetWindowFlags(w);
		if (minimized ? (flags & SDL_WINDOW_MINIMIZED) : !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)))
			return;
		assert(SDL_GetTicks() < deadline);
		SDL_Delay(10);
	}
}

static scene_t scene(SDL_Window *w, bool native, vrx_compile_mode_t mode)
{
	vrx_renderer_desc_t desc   = {.mode = mode, .encoders.workers = 2};
	scene_t             s      = {0};
	s.r                        = native ? vrx_vulkan_create(&(vrx_vulkan_desc_t){.window = w, .renderer = desc, .debug = true}) :
	                                      vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = w, .renderer = desc, .debug = true});
	const float    points[][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
	const uint16_t indices[]   = {0, 1, 2, 0, 2, 3};
	s.mesh                     = (vrx_geometry_t){.vertices.byte_size = sizeof(points), .indices.byte_size = sizeof(indices), .vertex_stride = 8, .index_format = VRX_INDEX_U16, .count = 6};
	assert(s.r && vrx_renderer_buffer(s.r, &(vrx_buffer_desc_t){sizeof(points), VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, points, &s.mesh.vertices.buffer));
	assert(vrx_renderer_buffer(s.r, &(vrx_buffer_desc_t){sizeof(indices), VRX_BUFFER_INDEX, VRX_MEMORY_GPU, NULL}, indices, &s.mesh.indices.buffer));
	if (native) {
		VkVertexInputAttributeDescription attr = {.format = VK_FORMAT_R32G32_SFLOAT};
		assert(vrx_vulkan_pipeline(s.r, &(vrx_vulkan_pipeline_desc_t){.vertex = vertex, .vertex_bytes = sizeof(vertex), .fragment = fragment, .fragment_bytes = sizeof(fragment), .attributes = &attr, .attribute_count = 1, .stride = 8, .instances = colors}, &s.pipeline));
		assert(vrx_vulkan_material(s.r, &(vrx_vulkan_material_t){0}, &s.material));
	} else {
		SDL_GPUDevice                 *device = vrx_sdlgpu_device(s.r);
		SDL_GPUShader                 *vs     = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
		                                                                    .code = (const Uint8 *)vertex, .code_size = sizeof(vertex), .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = 2, .num_uniform_buffers = 1});
		SDL_GPUShader                 *fs     = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
		                                                                    .code = (const Uint8 *)fragment, .code_size = sizeof(fragment), .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT});
		SDL_GPUVertexBufferDescription buffer = {.pitch = 8};
		SDL_GPUVertexAttribute         attr   = {.format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2};
		SDL_GPUColorTargetDescription  color  = {.format = SDL_GetGPUSwapchainTextureFormat(device, w)};
		assert(vs && fs && vrx_sdlgpu_pipeline(s.r, &(SDL_GPUGraphicsPipelineCreateInfo){.vertex_shader = vs, .fragment_shader = fs, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = &attr, .num_vertex_attributes = 1}, .target_info = {.color_target_descriptions = &color, .num_color_targets = 1}}, colors, &s.pipeline));
		SDL_ReleaseGPUShader(device, vs);
		SDL_ReleaseGPUShader(device, fs);
		assert(vrx_sdlgpu_material(s.r, &(vrx_sdlgpu_material_t){0}, &s.material));
	}
	return s;
}

static vrx_pass_desc_t pass(unsigned id, vrx_target_handle_t target, bool light)
{
	return (vrx_pass_desc_t){.id = id, .target = target, .phases = &strict, .phase_count = 1, .color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {light, light, light, 1}}};
}

static void record(scene_t s, const draw_t *order, unsigned n, bool split)
{
	vrx_gring_slice_t slice;
	assert(vrx_renderer_alloc(s.r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, n, colors}, &slice));
	SDL_FColor *instances = slice.cpu_ptr;
	for (unsigned i = 0; i < n; ++i) {
		draw_t d               = order[i];
		instances[i]           = (SDL_FColor){d.sequence == 10, d.sequence == 20, d.pass == B, 1};
		vrx_gcmd_indexed_t cmd = {.geometry = s.mesh, .instance_count = 1, .instances = slice.destination, .instance_owner = slice.instance_owner, .flags = VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS};
		cmd.instances.byte_offset += i * colors.stride;
		cmd.instances.byte_size = colors.stride;
		vrx_render_draw_t draw  = {.pass = d.pass, .sequence = d.sequence, .pipeline = s.pipeline, .material = s.material};
		assert(vrx_render_indexed(vrx_renderer_encoder(s.r, split ? i % 2 : 0), draw, &cmd));
	}
}

static void corrupt(vrx_renderer_t *r)
{
	const vrx_t2cmd_list_t *list = &r->commands;
	uint8_t                *copy = malloc(list->head);
	assert(copy);
	memcpy(copy, list->buffer, list->head);
	size_t starts[2], ends[2], passes = 0;
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, copy + pos, sizeof(op));
		if (op == VRX_T2OP_BEGIN_RENDER_PASS) {
			assert(passes < 2);
			starts[passes] = pos + vrx_t2_op_size(op);
			if (!passes) {
				// The other target is live and has the same attachment actions.
				uint32_t other = 1;
				memcpy(copy + pos + offsetof(vrx_t2cmd_render_pass_t, target), &other, sizeof(other));
				reject_commands(r, copy, list->head);
			}
		} else if (op == VRX_T2OP_END_RENDER_PASS)
			ends[passes++] = pos;
		pos += vrx_t2_op_size(op);
	}
	assert(passes == 2);
	reject_swapped(r, starts, ends);
	free(copy);
}

// Check the whole client against the expected painter order as well as a
// separate sorted rendering. Wait for the compositor to publish the frame.
static XImage *capture(SDL_Window *w, bool b, bool light, XImage *reference)
{
	SDL_PropertiesID props   = SDL_GetWindowProperties(w);
	Display         *display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
	Window           window  = SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
	int              width, height;
	assert(display && window && SDL_GetWindowSizeInPixels(w, &width, &height));
	assert(!reference || (width == reference->width && height == reference->height));
	for (unsigned retry = 0; retry < 100; ++retry) {
		SDL_Delay(20);
		SDL_PumpEvents();
		XImage *image = XGetImage(display, window, 0, 0, width, height, AllPlanes, ZPixmap);
		assert(image);
		bool match = true;
		for (int y = 0; match && y < height; ++y)
			for (int x = 0; x < width; ++x) {
				int           dx       = x < width / 2 ? x : width - x - 1;
				int           dy       = y < height / 2 ? y : height - y - 1;
				int           layer    = SDL_min(dx * 8 / width, dy * 8 / height);
				unsigned long expected = light ? 0xffffff : 0;
				if (layer)
					expected = (layer == 1 ? 0xff0000 : b && layer == 3 ? 0 :
					                                                      0xff00) |
					           (b ? 0xff : 0);
				unsigned long pixel = XGetPixel(image, x, y);
				if ((pixel & 0xffffff) != expected || (reference && XGetPixel(reference, x, y) != pixel)) {
					if (retry == 99)
						fprintf(stderr, "Window %c at %d,%d got %lx expected %lx\n", b ? 'B' : 'A', x, y, pixel, expected);
					match = false;
					break;
				}
			}
		if (match)
			return image;
		XDestroyImage(image);
	}
	abort();
}

static XImage *reference(scene_t s, SDL_Window *window, bool b, bool light)
{
	vrx_pass_desc_t p = pass(b ? B : A, (vrx_target_handle_t){0}, light);
	assert(vrx_renderer_begin(s.r, &(vrx_frame_desc_t){&p, 1}));
	record(s, sorted + (b ? 2 : 0), b ? 3 : 2, false);
	assert(vrx_renderer_end(s.r));
	return capture(window, b, light, NULL);
}

static void check(SDL_Window *w, bool b, bool light, XImage *ref)
{
	XImage *image = capture(w, b, light, ref);
	XDestroyImage(image);
}

static void windows(bool native, vrx_compile_mode_t mode)
{
	SDL_Window         *a = open_window(false), *b = open_window(true);
	scene_t             s = scene(a, native, mode), control = scene(b, native, VRX_COMPILE_REFERENCE);
	vrx_target_handle_t first = vrx_renderer_default_target(s.r), foreign = vrx_renderer_default_target(control.r);
	assert(first.id && foreign.id && first.id != foreign.id);
	vrx_pass_desc_t invalid = pass(B, foreign, false);
	assert(!vrx_renderer_begin(s.r, &(vrx_frame_desc_t){&invalid, 1}) && !vrx_renderer_release_target(s.r, foreign));
	XImage *ref_a[] = {reference(s, a, false, false), reference(s, a, false, true)};
	XImage *ref_b   = reference(control, b, true, false);
	XImage *light_b = reference(control, b, true, true);
	assert(SDL_SetWindowSize(b, 192, 144) && SDL_SyncWindow(b));
	XImage *large = reference(control, b, true, false);
	assert(vrx_renderer_destroy(control.r));
	SDL_DestroyWindow(b);
	b                                                                  = open_window(true);
	bool (*add)(vrx_renderer_t *, SDL_Window *, vrx_target_handle_t *) = native ? vrx_vulkan_register_window : vrx_sdlgpu_register_window;
	vrx_target_handle_t second, unused = {0};
	vrx_pass_desc_t     initial = pass(A, first, false);
	assert(vrx_renderer_begin(s.r, &(vrx_frame_desc_t){&initial, 1}));
	assert(!add(s.r, b, &unused) && !unused.id && vrx_renderer_cancel(s.r));
	assert(add(s.r, b, &second) && second.id && !add(s.r, b, &unused) && !unused.id);
	vrx_pass_desc_t passes[] = {pass(A, first, false), pass(B, second, false), {.id = 4, .target = first, .color.load = VRX_LOAD}};
	passes[1].color.load     = VRX_LOAD;
	assert(!vrx_renderer_begin(s.r, &(vrx_frame_desc_t){passes, 2}));
	passes[1].color.load  = VRX_CLEAR;
	passes[1].color.store = VRX_STORE_DISCARD;
	assert(vrx_renderer_begin(s.r, &(vrx_frame_desc_t){passes, 3}));
	assert(!vrx_renderer_release_target(s.r, second) && vrx_renderer_cancel(s.r));
	passes[1].color.store = VRX_STORE;

	enum { INTERLEAVED,
		TWO_WORKERS,
		MINIMIZED_B,
		RESIZED_B,
		UNAVAILABLE_B,
		FAILED_B,
		CLOSED_B,
		RECREATED_B,
		UNAVAILABLE_A,
		RESTORED_A };
	for (unsigned i = INTERLEAVED; i <= RESTORED_A; ++i) {
		// Alternate the clear around the draws so an old frame cannot pass.
		bool light = (i % 2) && i != RESTORED_A;
		passes[0]  = pass(A, first, light);
		passes[1]  = pass(B, passes[1].target, i == UNAVAILABLE_A);
		if (i == MINIMIZED_B)
			minimize(b, true);
		if (i == RESIZED_B) {
			minimize(b, false);
			assert(SDL_SetWindowSize(b, 192, 144) && SDL_SyncWindow(b));
		}
		if (i == CLOSED_B) {
			fail_idle = true;
			assert(!vrx_renderer_release_target(s.r, second));
			fail_idle = false;
			assert(vrx_renderer_release_target(s.r, second));
			SDL_DestroyWindow(b);
			assert(!vrx_renderer_begin(s.r, &(vrx_frame_desc_t){passes, 2}));
		}
		if (i == RECREATED_B) {
			b = open_window(true);
			assert(add(s.r, b, &passes[1].target) && passes[1].target.id != second.id);
			invalid.target = second;
			assert(!vrx_renderer_release_target(s.r, second) && !vrx_renderer_begin(s.r, &(vrx_frame_desc_t){&invalid, 1}));
		}
		unsigned count = i == TWO_WORKERS ? 3 : 2;
		if (i == CLOSED_B)
			count = 1;
		assert(vrx_renderer_begin(s.r, &(vrx_frame_desc_t){passes, count}));
		record(s, count == 1 ? sorted : shuffled, count == 1 ? 2 : 5, i % 2);
		assert(vrx_renderer_compile(s.r));
		if (i == INTERLEAVED) {
			assert(!vrx_renderer_release_target(s.r, second));
			corrupt(s.r);
			assert(vrx_renderer_compile(s.r));
		}
		acquisitions = 0;
		skip_acquire = i == UNAVAILABLE_B ? 2 : 0;
		if (i == UNAVAILABLE_A)
			skip_acquire = 1;
		fail_acquire = i == FAILED_B ? 2 : 0;
		assert(vrx_renderer_submit(s.r) == (i != FAILED_B));
		assert(acquisitions == (i == MINIMIZED_B || i == CLOSED_B ? 1u : 2u));
		assert(vrx_renderer_stats(s.r).outcome == (i == FAILED_B ? VRX_FRAME_FAILED : VRX_FRAME_SUBMITTED));
		if (i != UNAVAILABLE_A)
			check(a, false, light, ref_a[light]);
		if (i == UNAVAILABLE_A)
			check(b, true, true, light_b);
		else if (i != MINIMIZED_B && i != UNAVAILABLE_B && i != FAILED_B && i != CLOSED_B)
			check(b, true, false, i == RESIZED_B ? large : ref_b);
	}
	// The original window can also close first, without redirecting implicit passes.
	assert(vrx_renderer_release_target(s.r, first) && !vrx_renderer_default_target(s.r).id);
	SDL_DestroyWindow(a);
	passes[0].target.id = 0;
	assert(!vrx_renderer_begin(s.r, &(vrx_frame_desc_t){passes, 1}));
	passes[1] = pass(B, passes[1].target, true);
	assert(vrx_renderer_begin(s.r, &(vrx_frame_desc_t){passes + 1, 1}));
	record(s, sorted + 2, 3, false);
	assert(vrx_renderer_end(s.r));
	check(b, true, true, light_b);
	assert(vrx_renderer_destroy(s.r));
	SDL_DestroyWindow(b);
	XDestroyImage(ref_a[0]);
	XDestroyImage(ref_a[1]);
	XDestroyImage(ref_b);
	XDestroyImage(light_b);
	XDestroyImage(large);
	printf("%s %s passed B30 A20 B10 A10 B20, full window references, minimize, resize, release, recreate and failure recovery\n",
	native ? "Vulkan" : "SDL", mode == VRX_COMPILE_REFERENCE ? "reference" : "optimized");
}

int main(void)
{
	assert(SDL_Init(SDL_INIT_VIDEO));
	for (unsigned native = 0; native <= 1; ++native) {
		windows(native, VRX_COMPILE_REFERENCE);
		windows(native, VRX_COMPILE_OPTIMIZED);
	}
	SDL_Quit();
}
