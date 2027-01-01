// Link only into the integration probe. Drive the application's own event
// loop and inspect its public schedule, submission stats and presented image.
#include <SDL3/SDL.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <vulkan/vulkan.h>
#include <vrx.h>
#include "constraints/projection.h"
#include "recording/declarations.h"
#include "resources/geometry.h"
#include "backend/internal.h"
#include "../../../../support/rendering/shaders/arrow_layout.h"
#include "../../../../support/rendering/vertex.h"
#include <vrx/vrx_vulkan.h>
#include <vrx/vrx_sdlgpu.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../../support/gpu/transfers.h"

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
{"g", 96, 1}, {"vg", 96, 0}, {"v", 96, 1},
// Wide and tall, then restore the original size before resuming.
{"v", 96, 0}, {"v", 96, 1}, {"v", 96, 0}, {"v", 96, 1},
{"v", 96, 0}, {"v", 96, 1}, {" ", 96, 1}, {" ", 96, 1}};

static SDL_Point extent(unsigned step)
{
	if (step == 16 || step == 17)
		return (SDL_Point){1280, 600};
	if (step == 18 || step == 19)
		return (SDL_Point){700, 900};
	return (SDL_Point){WIDTH, HEIGHT};
}

static vrx_renderer_t               *renderer;
extern __typeof__(vrx_sdlgpu_create) __real_vrx_sdlgpu_create;
extern __typeof__(vrx_vulkan_create) __real_vrx_vulkan_create;
vrx_renderer_t                      *__wrap_vrx_sdlgpu_create(const vrx_sdlgpu_desc_t *d)
{
	vrx_sdlgpu_desc_t desc = *d;
	desc.renderer.mode     = atoi(getenv("MODE"));
	if (getenv("FAIL_RECORDING"))
		desc.renderer.encoders.draws = 1;
	return renderer = __real_vrx_sdlgpu_create(&desc);
}
vrx_renderer_t *__wrap_vrx_vulkan_create(const vrx_vulkan_desc_t *d)
{
	vrx_vulkan_desc_t desc = *d;
	desc.renderer.mode     = atoi(getenv("MODE"));
	if (getenv("FAIL_RECORDING"))
		desc.renderer.encoders.draws = 1;
	return renderer = __real_vrx_vulkan_create(&desc);
}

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
	if (!frame && getenv("NO_TITLE_COUNTS"))
		keys = " ";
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
	(void)logical;
	abort(); // The application must never run a second analysis.
}

static vrx_execution_plan_t        *compiled;
extern __typeof__(vrx_plan_compile) __real_vrx_plan_compile;
vrx_execution_plan_t               *__wrap_vrx_plan_compile(const vrx_graph_definition_t *definition)
{
	assert(!compiled && !frame && definition->choice_count == 2 && definition->work_count == 3 && !definition->edge_count);
	compiled = __real_vrx_plan_compile(definition);
	assert(compiled);
	return compiled;
}

vrx_execution_t *__wrap_vrx_build_compact_schedule(const vrx_logical_t *logical)
{
	(void)logical;
	abort(); // No frame-local analysis, including with G enabled.
}

extern __typeof__(vrx_renderer_cancel) __real_vrx_renderer_cancel;
bool                                   __wrap_vrx_renderer_cancel(vrx_renderer_t *r)
{
	assert(r == renderer && getenv("FAIL_RECORDING") && renderer->backend.ring.mapped_base);
	assert(__real_vrx_renderer_cancel(r) && !renderer->backend.ring.mapped_base);
	assert(vrx_renderer_stats(renderer).outcome == VRX_FRAME_FAILED);
	return true;
}

static void inspect(const vrx_t2cmd_list_t *list)
{
	const vrx_recording_t    *recording = renderer->frame.recording;
	const vrx_plan_frame_t   *selection = &recording->plan;
	const vrx_logical_desc_t *d         = &recording->joined->desc;
	const vrx_graph_t        *g         = selection->schedule->graph;
	const vrx_upload_plan_t  *plan      = list->ring->uploads;
	const Step               *step      = steps + frame / HOLD;
	unsigned                  count     = step->count;
	assert(selection->plan == compiled && selection->choice == step->overlay);
	assert(g->live_count == (step->overlay ? 3u : 1u) && plan->operation_count == g->live_count);
	assert(g->schedule[0]->work->id == 2 && plan->operations[0].render.work == 2);
	assert(plan->draw_count == 1 + step->overlay && plan->draws[0].instances == count);
	unsigned checked = 0;
	for (unsigned i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = d->versions + i;
		if (v->id == 3 || v->id == 4) {
			assert(v->write.slot == frame % VRX_FRAMES_IN_FLIGHT && v->write.generation == list->generation);
			assert(v->extent.buffer.byte_size == (v->id == 3 ? STRIDE * count : 8 * (count + 1)));
			++checked;
		}
		if (v->id == 5) {
			vrx_buffer_slice_t a = v->extent.buffer;
			assert(!a.byte_offset && a.byte_size == count * ARROW_VERTICES * sizeof(vertex_t));
			for (unsigned j = 0; j < d->work_count; ++j) {
				if (d->work[j].id == 1) {
					assert(d->work[j].kind == VRX_WORK_RENDER);
					const vrx_packet_t *packet = recording->joined->payloads[j].render.first->packet;
					assert(vrx_compare_slice(&a, &vrx_packet_geometry(packet)->vertices) == 0);
					++checked;
				}
				if (d->work[j].id == 3) {
					assert(d->work[j].kind == VRX_WORK_COMPUTE);
					const vrx_scheduled_dispatch_t *dispatch = &recording->joined->payloads[j].dispatch;
					assert(vrx_compare_slice(&a, &dispatch->buffers[2]) == 0);
					assert(dispatch->command.groups[0] == (count + ARROW_THREADS - 1) / ARROW_THREADS);
					++checked;
				}
			}
		}
	}
	assert(checked == 4);
	if (step->overlay) {
		assert(g->schedule[1]->work->id == 3 && g->schedule[2]->work->id == 1);
		assert(g->dependency_count == 2);
		for (unsigned j = 0; j < 2; j++) {
			vrx_dependency_t dep = g->dependencies[j];
			assert(dep.before == 2 + j && dep.after == 1 && (dep.reasons & VRX_DEP_RAW));
		}
	}
	++inspections;
}

/* Slot reuse still changes generational operands. Compare identical
 * attempts in fresh processes so even these handles must match. */
extern __typeof__(vrx_backend_submit) __real_vrx_backend_submit;
bool                                  __wrap_vrx_backend_submit(vrx_backend_t *b, const vrx_t2cmd_list_t *list)
{
	inspect(list);
	if (frame < 3 * HOLD) {
		FILE *trace = fopen(getenv("COMMANDS"), frame ? "ab" : "wb");
		assert(trace && fwrite(&list->head, sizeof(list->head), 1, trace) == 1);
		assert(fwrite(list->buffer, list->head, 1, trace) == 1);
		const vrx_upload_plan_t *plan = list->ring->uploads;
		assert(plan->used.count == 3);
		for (unsigned i = 0; i < plan->used.count; i++) {
			const vrx_upload_request_t *request = plan->requests + i;
			assert(request->arena == VRX_FRAME_STORAGE);
			assert(fwrite(request, sizeof(*request), 1, trace) == 1);
			assert(fwrite(vrx_record_address(list->ring, request->source_offset), request->bytes, 1, trace) == 1);
		}
		assert(!fclose(trace));
	}
	return __real_vrx_backend_submit(b, list);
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
	SDL_Point         size = extent(step);
	assert(XGetWindowAttributes(display, id, &attr) && attr.width == size.x && attr.height == size.y);
	XImage *image = XGetImage(display, id, 0, 0, size.x, size.y, AllPlanes, ZPixmap);
	assert(image && image->bits_per_pixel == 32 && image->red_mask == 0xff0000 && image->blue_mask == 0xff);
	char name[4096];
	int  n = snprintf(name, sizeof(name), "%s-%02u.bgra", getenv("CAPTURE"), step);
	assert(n > 0 && (size_t)n < sizeof(name));
	FILE *file = fopen(name, "wb");
	assert(file);
	for (int y = 0; y < size.y; y++)
		assert(fwrite(image->data + y * image->bytes_per_line, 4, size.x, file) == (size_t)size.x);
	assert(!fclose(file));
	XDestroyImage(image);
	SDL_Point next = extent(step + 1);
	if (next.x != size.x || next.y != size.y)
		assert(SDL_SetWindowSize(window, next.x, next.y) && SDL_SyncWindow(window));
}

bool __wrap_vrx_renderer_end(vrx_renderer_t *r)
{
	// Outside frame submission only the initial mesh and changed projection upload.
	unsigned i       = frame / HOLD;
	bool     resized = i && frame % HOLD == 0 && extent(i).x != extent(i - 1).x;
	unsigned mesh    = STRIDE == 16 ? 476 : 340;
	unsigned setup   = resized && STRIDE == 16 ? mesh : 0;
	if (!frame)
		setup = mesh + 104;
	assert(transfers == setup && regions == (!frame ? 2u : (unsigned)(setup != 0)));
	if (setup)
		printf("attempt=%u setup_bytes=%zu regions=%zu\n", frame + 1, transfers, regions);
	transfers = regions = 0;

	assert(r == renderer);
	bool                       ok    = __real_vrx_renderer_end(r);
	vrx_renderer_stats_t       stats = vrx_renderer_stats(renderer);
	const vrx_compile_stats_t *c     = &stats.compile;

	const Step *step = &steps[i];
	assert(inspections == 1);
	assert(c->declared_groups == 3 && c->live_groups == 1 + 2 * step->overlay);
	inspections = 0;
	assert(ok == (frame != SKIP_FRAME));
	assert(stats.outcome == (frame == SKIP_FRAME ? VRX_FRAME_SKIPPED : VRX_FRAME_SUBMITTED));
	assert(c->input_draws == 2 && c->emitted_draws == 1 + step->overlay && c->dispatches == step->overlay);
	assert(c->transferred_bytes == step->count * (STRIDE + 8 + 16) + 8 && c->instances == step->count + step->overlay);
	assert(c->emitted_copies == (atoi(getenv("MODE")) ? 3u : 2u));
	assert(transfers == (ok ? c->transferred_bytes : 0) && regions == (ok ? c->emitted_copies : 0));
	transfers = regions = 0;
	if (!getenv("NO_TITLE_COUNTS") && frame % HOLD == HOLD - 1)
		capture(i);
	frame++;
	return ok;
}
