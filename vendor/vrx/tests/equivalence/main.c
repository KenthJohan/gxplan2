#include "observations.h"
#include <inttypes.h>
#include <stdlib.h>

static const char *context, *path_name, *layout_name, *mode_name;
static unsigned    accepted, faults, known, individual, rejected, count_faults;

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

void report_rejection(const RefAnswers *answers)
{
	const char *reason = answers->verdict == REF_OK      ? "VRX restriction" :
	                     answers->verdict == REF_INVALID ? "invalid declaration" :
	                     answers->verdict == REF_UNSAFE  ? "unsafe binding" :
	                                                       "unsupported partition";
	printf("%-14s %-8s %-11s %-9s rejected (%s, general safe=%d minimum=%d)\n",
	context, path_name, layout_name, mode_name, reason, answers->safe, answers->minimum);
	++rejected;
}

static void require_match(const char *kind, Difference d)
{
	if (d.field) {
		fprintf(stderr, "%s %s %s %s: %s %s expected=%" PRIu64 " observed=%" PRIu64 " excess=%" PRId64 "\n",
		context, path_name, layout_name, mode_name, kind, d.field, d.expected, d.observed, (int64_t)d.observed - (int64_t)d.expected);
		exit(EXIT_FAILURE);
	}
}

void report(const RefAnswers *answers, const Profile *profile, const Expansion *actual, const vrx_t2cmd_list_t *list)
{
	const Counts *c       = &actual->counts;
	int           batches = c->draws + c->copies;
	RefVerdict    verdict = ref_check(answers, &actual->trace, actual->cuts);
	CHECK(verdict == REF_OK || verdict == REF_NONMINIMAL);
	CHECK(batches == (actual->records != 0) + __builtin_popcount(actual->cuts));
	CHECK((verdict == REF_OK) == (batches == answers->minimum));

	Counts limit = bounds(matching_order(answers, &actual->trace), answers->minimum, profile);
	require_match("bound", check_counts(profile, &limit, actual));
	require_match("counter", check_counters(profile, actual, &list->stats));
	CHECK(list->head == c->command_bytes && list->staging_size == c->entry_bytes + c->table_bytes);

	printf("%-14s %-8s %-11s %-9s batches=%d minimum=%d cuts=%#x order=",
	context, path_name, layout_name, mode_name, batches, answers->minimum, actual->cuts);
	for (int i = 0; i < actual->trace.nsteps; ++i)
		printf("%d", actual->trace.run[i].step.name);
	printf(" draws=%u draw_limit=%u binds=%u/%u/%u passes=%u uploads=%u bytes=%u+%u copies=%u/%uB T2=%zuB",
	c->draws, limit.draws, c->pipeline_binds, c->material_binds, c->vertex_binds + c->index_binds + c->payload_binds + c->table_binds,
	c->passes, c->uploads, c->entry_bytes, c->table_bytes, c->copies, c->copy_bytes, c->command_bytes);
	if (verdict == REF_NONMINIMAL) {
		bool reference = profile->mode == VRX_COMPILE_REFERENCE;
		CHECK(reference || profile->separated_repeat);
		individual += reference;
		known += !reference;
		printf(" %s excess_over_minimum=%d", reference ? "individual calls" : "known unordered repeat", batches - answers->minimum);
	}
	putchar('\n');
	++accepted;
}

void count_fault(Difference d, const char *field)
{
	CHECK(d.field && !strcmp(d.field, field) && d.observed == d.expected + 1);
	printf("  %s %s %s %s injected %s expected=%" PRIu64 " observed=%" PRIu64 " excess=1\n",
	context, path_name, layout_name, mode_name, field, d.expected, d.observed);
	++count_faults;
}

void reject_fault(const RefAnswers *answers, const Expansion *actual, RefVerdict why)
{
	CHECK(ref_check(answers, &actual->trace, actual->cuts) == why);
	++faults;
}

int main(void)
{
#ifdef VRX_TEST_ADDRESSING
	test_index_addressing();
#endif
	test_compiler();
	test_graph();
	printf("%u legal streams (%u known unordered repeats, %u reference above minimum), "
	       "%u expected rejections, %u correctness faults and %u count faults detected\n",
	accepted, known, individual, rejected, faults, count_faults);
#ifdef VRX_TEST_VULKAN
	test_vulkan_runs();
#endif
	return 0;
}
