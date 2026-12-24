/* Compile against each revision's own workload. Keep inspection outside timing. */
#include "run.c"
#include "intervals.h"

static void drain(void)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(images.context.gpu.device) == VK_SUCCESS);
}

static uint64_t process_ns(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return UINT64_C(1000000000) * t.tv_sec + t.tv_nsec;
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	scene_t s = {.name = argv[2], .draws = 10000, .views = 1, .live = 1, .indexed = true, .explicit = !strcmp(argv[2], "explicit")};
	(void)scenes;
#ifdef VRX_CONTROL
	(void)dispatch;
#endif
	open_device(!strcmp(argv[1], "vulkan"), VRX_COMPILE_OPTIMIZED, points);
	target_view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	enum { WARM = 32,
		FRAMES  = 101 };
	static timed_frame_t samples[WARM + FRAMES];
	uint64_t             start = 0, cpu = 0;
	for (unsigned i = 0; i < WARM + FRAMES; i++) {
		if (i == WARM) {
			drain();
			cpu   = process_ns();
			start = SDL_GetTicksNS();
		}
		record(s, camera(s, i));
		assert(vrx_renderer_end(r));
		samples[i] = (timed_frame_t){vrx_renderer_stats(r), intervals, 0};
	}
	drain();
	uint64_t elapsed = SDL_GetTicksNS() - start;
	cpu              = process_ns() - cpu;
	verify_output(s, camera(s, WARM + FRAMES - 1));
	printf("elapsed_ns=%" PRIu64 " process_ns=%" PRIu64 " retained_B=%zu\n", elapsed, cpu, retained(r));
	for (unsigned i = 0; i < WARM + FRAMES; i++)
		report(samples + i, i);
	close_device();
	return 0;
}
