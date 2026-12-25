/* Compile against each revision's own workload. Keep inspection outside timing. */
#define _GNU_SOURCE
#include <sys/resource.h>
#include <stdint.h>
static uint64_t prepare_ns;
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
	assert(argc == 3 || argc == 4);
	bool    measure_submit = argc == 4;
	scene_t s              = {0};
	for (unsigned j = 0; j < SDL_arraysize(scenes); ++j)
		if (!strcmp(argv[2], scenes[j].name))
			s = scenes[j];
	assert(s.name);
	open_device(!strcmp(argv[1], "vulkan"), measure_submit ? atoi(argv[3]) : VRX_COMPILE_OPTIMIZED, points);
	target_view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
#ifdef VRX_CONTROL
	dispatch = (vrx_dispatch_t){compute, {6, 1, 1}};
#endif
#ifdef VRX_REUSE
	if (getenv("VRX_USE_PLAN")) {
		assert(!s.explicit);
		selected = scene_definition(s);
	}
#endif
#ifdef VRX_SPACE
	enum { WARM = 0,
		FRAMES  = 1 };
#else
	enum { WARM = 32,
		FRAMES  = 101 };
#endif
	static timed_frame_t samples[WARM + FRAMES];
	static uint64_t      submit[WARM + FRAMES];
	uint64_t             start = 0, cpu = 0;
	struct rusage        before, after;
	for (unsigned i = 0; i < WARM + FRAMES; i++) {
		if (i == WARM) {
			drain();
			assert(!getrusage(RUSAGE_THREAD, &before));
			cpu   = process_ns();
			start = SDL_GetTicksNS();
		}
		record(s, camera(s, i));
		if (measure_submit) {
			assert(vrx_renderer_compile(r));
			uint64_t begin = SDL_GetTicksNS();
			assert(vrx_renderer_submit(r));
			submit[i] = SDL_GetTicksNS() - begin;
		} else
			assert(vrx_renderer_end(r));
		samples[i] = (timed_frame_t){vrx_renderer_stats(r), intervals, prepare_ns};
	}
	drain();
	uint64_t elapsed = SDL_GetTicksNS() - start;
	cpu              = process_ns() - cpu;
	assert(!getrusage(RUSAGE_THREAD, &after));
	printf("minor_faults=%ld ", after.ru_minflt - before.ru_minflt);
	verify_output(s, camera(s, WARM + FRAMES - 1));
	window_stats(r, elapsed, cpu);
#ifdef VRX_REUSE
	vrx_plan_release(selected);
#endif
	for (unsigned i = 0; i < WARM + FRAMES; i++) {
#ifdef VRX_BENCH_PASSES
		const vrx_compile_stats_t *a = &samples[i].stats.compile;
		assert(a->live_groups == s.live + a->dispatches);
#ifdef VRX_821
		unsigned groups = s.live, passes = s.live, loads = s.chain ? s.live - 1 : 0, stores = s.live;
#else
		unsigned groups = a->render_groups, passes = a->render_passes, loads = a->attachment_loads, stores = a->attachment_stores;
#endif
		printf("groups=%u passes=%u loads=%u stores=%u ", groups, passes, loads, stores);
#endif
		if (measure_submit)
			printf("submit_ns=%" PRIu64 " ", submit[i]);
		report(samples + i, i);
	}
	close_device();
	return 0;
}
