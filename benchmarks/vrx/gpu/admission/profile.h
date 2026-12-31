#pragma once

// Profile the complete menu in either order. The selected workload has
// separate immutable plans but one device and the original slot capacities.
static void profile(Scene *s, unsigned api, unsigned cost, bool audit, bool reverse)
{
	enum { LIMIT = VIEWS + CAMERAS - 1,
		LENGTH   = VRX_FRAMES_IN_FLIGHT * PERIOD };
	Scene    plans[LIMIT];
	unsigned count = 0;
	for (unsigned n = 1; n <= VIEWS; ++n) {
		Scene selection     = *s;
		selection.views     = n;
		selection.producers = (n + s->readers - 1) / s->readers;
		plans[count++]      = selection;
		if (n < VIEWS && n % s->readers == 0) {
			// One additional flag is required even with no draw reading
			// its prefix. Its matched neighbor has exactly the same colors.
			selection.producers++;
			plans[count++] = selection;
		}
	}
	for (unsigned j = 0; j < count; ++j)
		plans[j].plan = make_plan(&plans[j]);
	drain(s);
	printf("api=%u height=%u readers=%u post=%u cost=%u audit=%u reverse=%u plans=%u\n",
	api, s->height, s->readers, s->post, cost, audit, reverse, count);
	Frame    frames[LIMIT * LENGTH];
	uint64_t cpu = ns(CLOCK_PROCESS_CPUTIME_ID), start = now();
	for (unsigned j = 0; j < count; ++j) {
		const Scene *plan = &plans[reverse ? count - 1 - j : j];
		if (audit) {
			printf("views=%u producers=%u\n", plan->views, plan->producers);
			audit_frames(plan, j * LENGTH);
		} else {
			for (unsigned i = j * LENGTH; i < (j + 1) * LENGTH; ++i)
				frames[i] = frame(plan, i);
		}
	}
	if (!audit) {
		uint64_t submitted = now();
		drain(s);
		uint64_t end = now();
		cpu          = ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
		printf("elapsed=%" PRIu64 " cpu=%" PRIu64 " drain=%" PRIu64 "\n", end - start, cpu, end - submitted);
		for (unsigned i = 0; i < count * LENGTH; ++i)
			report(i, &frames[i]);
	}
	// The common device owner releases the last plan at teardown.
	s->plan = plans[0].plan;
	for (unsigned j = 1; j < count; ++j)
		vrx_plan_release(plans[j].plan);
}
