// Link only into the integration probe. Drive the application's own event
// loop and inspect its public schedule, submission stats and presented image.
#include <SDL3/SDL.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <vulkan/vulkan.h>
#include <vrx.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum { HOLD    = 7,
	SKIP_FRAME = 3,
	WIDTH      = 1120,
	HEIGHT     = 700 };
typedef struct {
	const char *keys;
	unsigned    count, overlay;
} Step;

static const Step steps[] = {
{" g", 96, 1}, {"v", 96, 0}, {"v", 96, 1},
{"v+", 112, 0}, {"v", 112, 1}, {"v--", 80, 0}, {"v", 80, 1},
{"v-----", 16, 0}, {"v", 16, 1},
{"v++++++++++++++++++++++++++++++++", 512, 0}, {"v", 512, 1},
{"v--------------------------", 96, 0}, {"v", 96, 1},
{"g", 96, 1}, {"vg", 96, 0}, {"v", 96, 1}, {" ", 96, 1}, {" ", 96, 1}};
static unsigned    frame, inspections;
static SDL_Window *window;

extern __typeof__(SDL_PollEvent)                         __real_SDL_PollEvent;
extern __typeof__(SDL_SetWindowTitle)                    __real_SDL_SetWindowTitle;
extern __typeof__(vrx_graph_build)                       __real_vrx_graph_build;
extern __typeof__(vrx_renderer_end)                      __real_vrx_renderer_end;
extern __typeof__(SDL_WaitAndAcquireGPUSwapchainTexture) __real_SDL_WaitAndAcquireGPUSwapchainTexture;
extern __typeof__(vkAcquireNextImageKHR)                 __real_vkAcquireNextImageKHR;

bool __wrap_SDL_PollEvent(SDL_Event *event)
{
	static unsigned cursor;
	if (__real_SDL_PollEvent(event))
		return true;
	assert(frame / HOLD < SDL_arraysize(steps));
	const char *keys = steps[frame / HOLD].keys;
	if (frame % HOLD == 0 && keys[cursor]) {
		*event = (SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = (SDL_Keycode)keys[cursor++]}};
		return true;
	}
	cursor = 0;
	return false;
}

bool __wrap_SDL_SetWindowTitle(SDL_Window *w, const char *text)
{
	window = w;
	printf("%u %s\n", frame, text);
	return __real_SDL_SetWindowTitle(w, text);
}

// Only acquisition is injected. Real command buffers and fences still rotate.
bool __wrap_SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *cmd, SDL_Window *w, SDL_GPUTexture **image, Uint32 *width, Uint32 *height)
{
	if (frame != SKIP_FRAME)
		return __real_SDL_WaitAndAcquireGPUSwapchainTexture(cmd, w, image, width, height);
	*image = NULL;
	return true;
}

VkResult __wrap_vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR chain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t *index)
{
	if (frame == SKIP_FRAME)
		return VK_ERROR_OUT_OF_DATE_KHR;
	return __real_vkAcquireNextImageKHR(device, chain, timeout, semaphore, fence, index);
}

vrx_graph_t *__wrap_vrx_graph_build(const vrx_logical_t *logical)
{
	const vrx_logical_desc_t *d = logical->desc;
	vrx_graph_t              *g = __real_vrx_graph_build(logical);
	assert(g && d->work_count == 3 && !d->edge_count && d->root_count == 1);
	assert(d->versions[0].write.slot == frame % VRX_FRAMES_IN_FLIGHT);
	assert(g->live_count == (steps[frame / HOLD].overlay ? 3u : 1u));
	assert(g->schedule[0]->work->id == 2);
	if (g->live_count == 3) {
		assert(g->schedule[1]->work->id == 3 && g->schedule[2]->work->id == 1);
		assert(g->dependency_count == 2);
		for (unsigned j = 0; j < 2; j++) {
			vrx_dependency_t dep = g->dependencies[j];
			assert(dep.before == 2 + j && dep.after == 1 && (dep.reasons & VRX_DEP_RAW));
		}
	}
	inspections++;
	return g;
}

static void capture(unsigned step)
{
	// Wait for presentation, then read only this example's client area.
	SDL_Delay(100);
	SDL_PropertiesID props   = SDL_GetWindowProperties(window);
	Display         *display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
	Window           id      = SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
	assert(display && id);
	XWindowAttributes attr;
	assert(XGetWindowAttributes(display, id, &attr) && attr.width == WIDTH && attr.height == HEIGHT);
	XImage *image = XGetImage(display, id, 0, 0, WIDTH, HEIGHT, AllPlanes, ZPixmap);
	assert(image && image->bits_per_pixel == 32 && image->red_mask == 0xff0000 && image->blue_mask == 0xff);
	char name[4096];
	int  n = snprintf(name, sizeof(name), "%s-%02u.bgra", getenv("CAPTURE"), step);
	assert(n > 0 && (size_t)n < sizeof(name));
	FILE *file = fopen(name, "wb");
	assert(file);
	for (int y = 0; y < HEIGHT; y++)
		assert(fwrite(image->data + y * image->bytes_per_line, 4, WIDTH, file) == WIDTH);
	assert(!fclose(file));
	XDestroyImage(image);
}

bool __wrap_vrx_renderer_end(vrx_renderer_t *renderer)
{
	bool                       ok    = __real_vrx_renderer_end(renderer);
	vrx_renderer_stats_t       stats = vrx_renderer_stats(renderer);
	const vrx_compile_stats_t *c     = &stats.compile;
	unsigned                   i     = frame / HOLD;
	const Step                *step  = &steps[i];
	assert(inspections == (i != 13));
	inspections = 0;
	assert(ok == (frame != SKIP_FRAME));
	assert(stats.outcome == (frame == SKIP_FRAME ? VRX_FRAME_SKIPPED : VRX_FRAME_SUBMITTED));
	assert(c->input_draws == 2 && c->emitted_draws == 1 + step->overlay && c->dispatches == step->overlay);
	assert(c->transferred_bytes == step->count * 88 + 8 && c->instances == step->count + step->overlay);
	if (frame % HOLD == HOLD - 1)
		capture(i);
	frame++;
	return ok;
}
