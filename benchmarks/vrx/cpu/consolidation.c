/* Untimed probes. Each public Work result goes on to the unmodified
 * executor and oracle. Compare declaration indices, never addresses. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <SDL3/SDL_stdinc.h>
#include "../gpu/graph/space.h"

#ifdef VRX_GRAPH_SPACE
#include <vrx.h>
extern __typeof__(vrx_graph_build) __real_vrx_graph_build;

vrx_graph_t *__wrap_vrx_graph_build(const vrx_logical_t *logical)
{
	tracing            = true;
	vrx_graph_t *graph = __real_vrx_graph_build(logical);
	tracing            = false;
	space_report(true);
	return graph;
}
#else
#include <vrx/vrx_work.h>
extern __typeof__(work_compile) measured_compile;

static void operands(const size_t *ids, size_t count)
{
	printf(" [");
	for (size_t i = 0; i < count; ++i)
		printf(" %zu", ids[i]);
	printf(" ]");
}

work_diagnostic __wrap_work_compile(const work_program *input, work_binding binding,
work_profile profile, work_plan *p)
{
	tracing           = true;
	work_diagnostic d = measured_compile(input, binding, profile, p);
	tracing           = false;
	printf("work %zu %d ", input->operation_count, d.status);
	space_report(true);
	printf("result %zu %zu %u %s\n", d.first, d.second, d.reasons, d.message ? d.message : "");
	for (size_t i = 0; i < p->step_count; ++i) {
		work_step s = p->steps[i];
		printf("step %td", s.operation - input->operations);
		operands(s.reads, s.read_count);
		operands(s.writes, s.write_count);
		putchar('\n');
	}
	for (size_t i = 0; i < p->output_count; ++i) {
		work_exit out = p->outputs[i];
		printf("output %td", out.output - input->outputs);
		operands(out.reads, out.output->read.region.count);
		putchar('\n');
	}
	for (size_t i = 0; i < p->source_count; ++i) {
		work_source s = p->sources[i];
		printf("source %td %zu %zu %zu %zu %zu %zu\n", s.version - input->versions,
		s.cell, s.writer, s.location.allocation, s.location.offset, s.first, s.last);
	}
	for (size_t i = 0; i < p->dependency_count; ++i) {
		work_dependency e = p->dependencies[i];
		printf("edge %zu %zu %u\n", e.pair.before, e.pair.after, e.reasons);
	}
	for (size_t i = 0; i < p->batch_count; ++i) {
		work_batch b = p->batches[i];
		printf("batch %zu %zu %zu\n", b.first, b.count, b.batch_class);
	}
	return d;
}
#endif
