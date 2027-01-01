#pragma once
#include "../../src/rendering/constraints/projection.h"
#include <stdio.h>
#include <stdlib.h>

/* Diff the same fixtures against another build without recording pointers,
 * allocation order or padding. The caller checks both publications first. */
static void projection(const char *path, uint32_t choice, const vrx_graph_t *g, const vrx_execution_t *steps)
{
	if (!getenv("VRX_TRACE_PROJECTIONS"))
		return;
	printf("%s %u", path, choice);
	if (!g) {
		printf(" reject %s\n", vrx_logical_error());
		return;
	}
	printf(" live %u", g->live_count);
	for (uint32_t i = 0; i < g->live_count; ++i) {
		const vrx_work_group_t *group = g->schedule[i];
		printf(" %u/%u/%u/%u/%u", group->work->id, group->pass, group->phase,
		steps->steps[i].group, (unsigned)steps->steps[i].order_after);
	}
	printf(" pairs %zu", g->dependency_count);
	for (size_t i = 0; i < g->dependency_count; ++i) {
		vrx_dependency_t d = g->dependencies[i];
		printf(" %u/%u/%u", d.before, d.after, d.reasons);
	}
	putchar('\n');
}
