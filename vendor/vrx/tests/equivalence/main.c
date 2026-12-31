#include "observations.h"
#include <stdlib.h>

static const char *context, *path_name, *layout_name, *mode_name;
static unsigned    accepted, faults, nonminimal, rejected;

void describe(const char *name, Path path, Layout layout, vrx_compile_mode_t mode)
{
	static const char *layouts[] = {"contiguous", "interleaved", "shuffled"};
	static const char *paths[]   = {"explicit", "graph", "plan"};
	context                      = name;
	path_name                    = paths[path];
	layout_name                  = layouts[layout];
	mode_name                    = mode == VRX_COMPILE_REFERENCE ? "reference" : "optimized";
}

void describe_setup(const char *name)
{
	context     = name;
	path_name   = "plan";
	layout_name = "setup";
	mode_name   = "-";
}

void fail_check(int line, const char *file, const char *condition)
{
	fprintf(stderr, "%s:%d %s %s %s %s: %s\n", file, line, context, path_name, layout_name, mode_name, condition);
	fprintf(stderr, "VRX: %s\n", vrx_logical_error());
	exit(EXIT_FAILURE);
}

vrx_encoder_t worker(vrx_frame_t *frame, Layout layout, unsigned i, unsigned n)
{
	static const unsigned scatter[REF_VERSIONS] = {2, 0, 1, 1, 0, 2};
	CHECK(i < n && n <= REF_VERSIONS);
	unsigned owner = layout == CONTIGUOUS ? 2 * i / n : layout == INTERLEAVED ? i % 2 :
	                                                                            scatter[i];
	return vrx_frame_encoder(frame, owner);
}

void report(const RefAnswers *answers, const Expansion *actual)
{
	printf("%-14s %-8s %-11s %-9s ", context, path_name, layout_name, mode_name);
	if (!actual) {
		const char *reason = answers->verdict == REF_OK      ? "VRX restriction" :
		                     answers->verdict == REF_INVALID ? "invalid declaration" :
		                     answers->verdict == REF_UNSAFE  ? "unsafe binding" :
		                                                       "unsupported partition";
		printf("rejected (%s, general safe=%d minimum=%d)\n", reason, answers->safe, answers->minimum);
		++rejected;
		return;
	}
	RefVerdict verdict = ref_check(answers, &actual->trace, actual->cuts);
	printf("batches=%d minimum=%d cuts=%#x order=", actual->batches, answers->minimum, actual->cuts);
	for (int i = 0; i < actual->trace.nsteps; ++i)
		printf("%d", actual->trace.run[i].step.name);
	printf(" %s\n", verdict == REF_NONMINIMAL ? "legal extra batches" : verdict == REF_OK ? "minimum" :
	                                                                                        "FAILED");
	CHECK(verdict == REF_OK || verdict == REF_NONMINIMAL);
	CHECK((verdict == REF_OK) == (actual->batches == answers->minimum));
	nonminimal += verdict == REF_NONMINIMAL;
	++accepted;
}

void reject_fault(const RefAnswers *answers, const Expansion *actual, RefVerdict why)
{
	CHECK(ref_check(answers, &actual->trace, actual->cuts) == why);
	++faults;
}

int main(void)
{
	test_compiler();
	test_graph();
	printf("%u legal streams (%u above minimum), %u expected rejections, %u faults detected\n",
	accepted, nonminimal, rejected, faults);
	return 0;
}
