/* Compile with the unmodified 7F.2 scene, recorder and readback functions. */
#include "view_fixture.h"

static uint64_t submit_ns, queue_ns;

extern __typeof__(vrx_renderer_submit) __real_vrx_renderer_submit;
bool                                   __wrap_vrx_renderer_submit(vrx_renderer_t *renderer)
{
	uint64_t t  = SDL_GetTicksNS();
	bool     ok = __real_vrx_renderer_submit(renderer);
	submit_ns   = SDL_GetTicksNS() - t;
	return ok;
}

extern __typeof__(SDL_SubmitGPUCommandBufferAndAcquireFence) __real_SDL_SubmitGPUCommandBufferAndAcquireFence;
SDL_GPUFence                                                *__wrap_SDL_SubmitGPUCommandBufferAndAcquireFence(SDL_GPUCommandBuffer *cmd)
{
	uint64_t      t     = SDL_GetTicksNS();
	SDL_GPUFence *fence = __real_SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	queue_ns            = SDL_GetTicksNS() - t;
	return fence;
}

extern __typeof__(vkQueueSubmit) __real_vkQueueSubmit;
VkResult                         __wrap_vkQueueSubmit(VkQueue queue, uint32_t count, const VkSubmitInfo *info, VkFence fence)
{
	uint64_t t      = SDL_GetTicksNS();
	VkResult result = __real_vkQueueSubmit(queue, count, info, fence);
	queue_ns        = SDL_GetTicksNS() - t;
	return result;
}

int main(int argc, char **argv)
{
	assert(argc == 5);
	unsigned warm = atoi(argv[2]), count = atoi(argv[3]);
	bool     reverse = atoi(argv[4]);
	assert((warm == 5 || warm == 32) && (count == 32 || count == FRAMES));
	open_device(!strcmp(argv[1], "vulkan"), false, VRX_COMPILE_OPTIMIZED, points);
	dispatch    = (vrx_dispatch_t){compute, {6, 1, 1}};
	target_view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	puts("scene,frame,frame_ns,compile_ns,partition_ns,submit_ns,queue_ns,draws,dispatches,transfer_B,window_ns,cpu_ns");
	for (unsigned j = 0; j < SDL_arraysize(scenes); ++j) {
		scene_t s = scenes[reverse ? SDL_arraysize(scenes) - 1 - j : j];
		struct {
			vrx_renderer_stats_t stats;
			uint64_t             submit, queue;
		} samples[32 + FRAMES];
		uint64_t cpu = 0, start = 0;
		for (unsigned i = 0; i < warm + count; ++i) {
			if (i == warm) {
				drain();
				cpu   = process();
				start = SDL_GetTicksNS();
			}
			submit_ns = queue_ns = 0;
			frame(s, i < warm ? i : i - warm);
			samples[i].stats  = vrx_renderer_stats(r);
			samples[i].submit = submit_ns;
			samples[i].queue  = queue_ns;
		}
		drain();
		uint64_t elapsed = SDL_GetTicksNS() - start;
		cpu              = process() - cpu;
		verify_output(s, camera(s, count - 1));
		for (unsigned i = 0; i < warm + count; ++i) {
			vrx_compile_stats_t a = samples[i].stats.compile;
			printf("%s,%d,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
			s.name, (int)i - (int)warm, samples[i].stats.cpu_frame_ns, a.compile_ns, a.partition_ns, samples[i].submit, samples[i].queue,
			a.emitted_draws, a.dispatches, a.transferred_bytes, elapsed, cpu);
		}
	}
	close_device();
}
