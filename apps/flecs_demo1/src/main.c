#include "Vrx.h"
#include <string.h>

static Config   cases[128];
static unsigned count;
static void     add(Config config)
{
	REQUIRE(count < SDL_arraysize(cases));
	cases[count++] = config;
}

static void suite(void)
{
	for (unsigned scene = FOREST; scene <= UI; scene++) {
		for (unsigned grouped = 0; grouped < 2; grouped++)
			add((Config){.scene = scene, .workers = 4, .grouped = grouped});
	}
	for (unsigned workers = 1; workers <= 8; workers *= 2) {
		for (unsigned allocation = WHOLE; allocation <= WORKER; allocation++)
			add((Config){.scene = ASTEROIDS, .workers = workers, .layout = RELATIONS, .allocation = allocation});
		if (workers != 4)
			add((Config){.scene = FOREST, .workers = workers});
	}
	for (unsigned layout = HANDLES; layout <= HYBRID; layout++) {
		if (layout != HANDLES)
			add((Config){.scene = ASTEROIDS, .workers = 4, .layout = layout, .grouped = true});
		if (layout != HANDLES && layout != RELATIONS)
			add((Config){.scene = ASTEROIDS, .workers = 4, .layout = layout});
	}
	for (unsigned reuse = 0; reuse < 2; reuse++)
		for (unsigned vis = ALL; vis <= GROUPS; vis++)
			if (reuse || vis != ALL)
				add((Config){.scene = CITY, .workers = 4, .visibility = vis, .reuse = reuse, .grouped = true});
	const unsigned rates[] = {0, 1, 5, 10, 25, 50, 100};
	for (unsigned i = 0; i < SDL_arraysize(rates); i++)
		for (unsigned scattered = 0; scattered < 2; scattered++)
			for (unsigned incremental = 0; incremental < 2; incremental++)
				add((Config){.scene = CHURN, .workers = 1, .rate = rates[i], .incremental = incremental, .scattered = scattered, .grouped = true});
	add((Config){.scene = CROWD, .workers = 8, .simulation = COMMON});
	add((Config){.scene = CROWD, .workers = 4, .simulation = SPLIT});
}

int main(int argc, char **argv)
{
	test_pool();
	graphics_init();
	if (argc == 1)
		run_case((Config){.scene = MIXED_WORLD, .workers = 4, .grouped = true}, 1);
	else {
		REQUIRE(argc == 2 && (!strcmp(argv[1], "forward") || !strcmp(argv[1], "reverse") || !strcmp(argv[1], "check")));
		suite();
		for (unsigned i = 0; i < count; i++) {
			Config c = cases[!strcmp(argv[1], "reverse") ? count - 1 - i : i];
			fprintf(stderr, "case %u/%u scene %d layout %d\n", i + 1, count, c.scene, c.layout);
			run_case(c, !strcmp(argv[1], "check") ? 1 : 101);
		}
	}
	graphics_fini();
	return 0;
}
