/* One measurement loop for all five builds. No analysis or readbacks
 * inside timing. Count CPU across the entire continuous window. */
#include "fixture.h"
#include <time.h>
#ifdef VRX_CURRENT
#include "combined.h"
#endif

enum { WARM = 32,
	COUNT   = 101,
	TOTAL   = WARM + 2 * COUNT };
typedef struct {
	vrx_renderer_stats_t stats;
	uint64_t             build, frame, latency;
} sample_t;

static uint64_t cpu_time(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t));
	return UINT64_C(1000000000) * t.tv_sec + t.tv_nsec;
}

#ifndef VRX_7F
static void drain(void)
{
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkDeviceWaitIdle(images.context.gpu.device) == VK_SUCCESS);
}
#endif

static void report(const sample_t *s, unsigned index, scene_t scene)
{
	const vrx_compile_stats_t *a = &s->stats.compile;
#ifndef VRX_CURRENT
	/* Every historical view is a separate clear and store. */
	printf("groups=%u passes=%u loads=0 stores=%u ", scene.explicit ? 0 : scene.live, scene.live, scene.live);
#else
	(void)scene;
	vrx_transient_stats_t t = a->transient;
	printf("groups=%u passes=%u loads=%u stores=%u peak_live=%" PRIu64 " bound=%" PRIu64 " allocated=%" PRIu64 " retained=%" PRIu64 " hits=%u misses=%u aliases=%u ", a->render_groups, a->render_passes, a->attachment_loads, a->attachment_stores, t.peak_live, t.bound, t.allocated, t.retained, t.hits, t.misses, t.aliases);
#endif
	printf("frame=%u build_ns=%" PRIu64 " partition_ns=%" PRIu64 " compile_ns=%" PRIu64 " frame_ns=%" PRIu64 " latency_ns=%" PRIu64
	       " inputs=%u draws=%u dispatches=%u instances=%" PRIu64 " copies=%u transfer_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu peak_B=%" PRIu64 "\n",
	index, s->build, a->partition_ns, a->compile_ns, s->frame, s->latency, a->input_draws, a->emitted_draws, a->dispatches, a->instances, a->emitted_copies, a->transferred_bytes, a->t1_bytes, s->stats.command_bytes, a->peak_bytes);
}

int main(int argc, char **argv)
{
	assert(argc == 5 || argc == 6);
	bool               native = !strcmp(argv[1], "vulkan"), audit = argc == 6;
	vrx_compile_mode_t mode = atoi(argv[2]);
	scene_t            s    = {0};
	for (unsigned j = 0; j < SDL_arraysize(scenes); j++)
		if (!strcmp(argv[3], scenes[j].name))
			s = scenes[j];
	uint64_t setup = 0;
#ifdef VRX_CURRENT
	unsigned choice   = !strcmp(argv[3], "partial") ? EFFECT : !strcmp(argv[3], "culled") ? EMPTY :
	                                                                                        ALL;
	bool     combined = !s.name, rebuild = !strcmp(argv[4], "rebuild"), adaptive = !strcmp(argv[4], "adaptive");
	output_t outputs[3] = {0};
	FILE    *pixels     = NULL;
	if (combined) {
		assert(choice != ALL || !strcmp(argv[3], "combined"));
		pixels = fopen(argv[3], "wb");
		assert(pixels);
		open_configured_device(native, points, (vrx_renderer_desc_t){.mode = mode, .limits = {1024, 512, 512, 512, 32}, .encoders = {1, 4, 4096}}, audit);
		if (!rebuild) {
			uint64_t start = SDL_GetTicksNS();
			selected       = combined_plan(!strcmp(argv[4], "independent"), choice != EMPTY);
			setup          = SDL_GetTicksNS() - start;
			assert(selected);
		}
	} else
#endif
	{
		assert(s.name && !audit);
#ifdef VRX_7F
		open_device(native, false, mode, points);
#else
		open_device(native, mode, points);
#endif
#ifdef VRX_LOGICAL
		dispatch = (vrx_dispatch_t){compute, {6, 1, 1}};
#endif
		target_view = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
#ifdef VRX_CURRENT
		if (!strcmp(argv[4], "plan")) {
			uint64_t start = SDL_GetTicksNS();
			selected       = scene_definition(s);
			setup          = SDL_GetTicksNS() - start;
		}
#endif
	}
	static sample_t samples[TOTAL];
	unsigned        total = audit ? 9 : TOTAL;
	uint64_t        cpu = 0, wall = 0;
	for (unsigned i = 0; i < total; i++) {
		if (i == WARM) {
			drain();
			cpu  = cpu_time();
			wall = SDL_GetTicksNS();
		}
		sample_t *sample = samples + i;
		uint64_t  start  = SDL_GetTicksNS();
#ifdef VRX_CURRENT
		if (combined) {
			if (rebuild) {
				selected      = combined_plan(false, choice != EMPTY);
				sample->build = SDL_GetTicksNS() - start;
				assert(selected);
			}
			record_combined(selected, choice, adaptive, i, outputs + i % 3, audit);
			if (rebuild) {
				vrx_plan_release(selected);
				selected = NULL;
			}
		} else
#endif
			record(s, camera(s, i >= WARM + COUNT ? i - WARM - COUNT : i));
		if (!vrx_renderer_end(r)) {
			fprintf(stderr, "frame %u %s %s\n", i, vrx_logical_error(), SDL_GetError());
			abort();
		}
		sample->frame = SDL_GetTicksNS() - start;
		if (i >= WARM + COUNT) {
			drain();
			sample->latency = SDL_GetTicksNS() - start;
		}
		sample->stats = vrx_renderer_stats(r);
		if (i == WARM + COUNT - 1) {
			drain();
			wall = SDL_GetTicksNS() - wall;
			cpu  = cpu_time() - cpu;
		}
#ifdef VRX_CURRENT
		if (combined) {
			if (audit)
				check_schedule(choice);
			assert(sample->stats.outcome == (choice == EMPTY ? VRX_FRAME_EMPTY : VRX_FRAME_SUBMITTED));
			assert(sample->stats.compile.live_groups == (choice == ALL ? 6u : choice == EFFECT ? 2u :
			                                                                                     0u));
			if ((audit && i % 3 == 2) || i == total - 1)
				for (unsigned j = 0; j < 3; j++)
					check_combined(outputs + j, choice, pixels);
		} else
#endif
			assert(sample->stats.outcome == VRX_FRAME_SUBMITTED);
	}
#ifdef VRX_CURRENT
	vrx_plan_release(selected);
	if (combined)
		assert(!fclose(pixels));
	else
#endif
		verify_output(s, camera(s, COUNT - 1));
	printf("elapsed_ns=%" PRIu64 " process_ns=%" PRIu64 " setup_ns=%" PRIu64 "\n", wall, cpu, setup);
	for (unsigned i = 0; i < total; i++)
		report(samples + i, i + 1, s);
	close_device();
	return 0;
}
