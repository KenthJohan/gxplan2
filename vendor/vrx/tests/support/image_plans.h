#pragma once
#include "plan_inputs.h"

/* The CPU adjacency and GPU image checks use the same plan definitions. */
#define PLAN_COUNT(a) (sizeof(a) / sizeof((a)[0]))

static vrx_execution_plan_t *image_plan(void)
{
	vrx_version_t versions[] = {
	plan_buffer(1, 1, 72, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(3, 3, 256, VRX_IMPORTED_INITIALIZED), plan_buffer(10, 10, 64, VRX_IMPORTED_INITIALIZED),
	plan_image(4, 4, VRX_IMPORTED_INITIALIZED), plan_image(5, 5, VRX_IMPORTED_INITIALIZED),
	plan_image(6, 6, VRX_PRODUCED), plan_image(7, 6, VRX_PRODUCED), plan_image(8, 6, VRX_PRODUCED), plan_image(9, 6, VRX_PRODUCED)};
	const vrx_plan_buffer_t rules[]  = {{1, {0, 8, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {1, 64, 64}, 0}, {10, {1, 64, 64}, 0}};
	vrx_attachment_t        colors[] = {plan_color(0, 6), plan_color(6, 7), plan_color(7, 8), plan_color(0, 9)};
	colors[3].clear[0]               = 1;
	colors[3].clear[2]               = 0;
	vrx_access_t        inputs[]     = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(4, VRX_ACCESS_SAMPLED), plan_read(5, VRX_ACCESS_SAMPLED),
	           plan_read(2, VRX_ACCESS_INDEX), plan_read(3, VRX_ACCESS_STORAGE)};
	vrx_render_group_t  render[4];
	vrx_work_t          work[4];
	const vrx_work_id_t ids[]    = {32, 20, 4, 17};
	const unsigned      counts[] = {5, 5, 3, 0};
	for (unsigned i = 0; i < 4; ++i) {
		render[i] = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		work[i]   = (vrx_work_t){.id = ids[i], .render = render + i, .accesses = inputs, .access_count = counts[i]};
	}
	const vrx_logical_phase_t phases[] = {{10, VRX_PHASE_STRICT, (vrx_work_id_t[]){32, 17, 4}, 3}, {20, VRX_PHASE_OPAQUE, ids + 1, 1}};
	const vrx_logical_pass_t  passes[] = {{31, phases, 1}, {20, phases + 1, 1}};
	const vrx_root_t          roots[]  = {{VRX_ROOT_EXPORT, 8}, {VRX_ROOT_EXPORT, 9}};
	const vrx_root_set_t      sets[]   = {{roots, 1}, {roots + 1, 1}, {0}};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = PLAN_COUNT(versions), .buffers = rules, .buffer_count = PLAN_COUNT(rules), .work = work, .work_count = 4, .passes = passes, .pass_count = 2, .choices = sets, .choice_count = 3});
}

static vrx_execution_plan_t *overwrite_plan(bool copy)
{
	vrx_version_t versions[] = {
	plan_buffer(1, 1, 256, VRX_IMPORTED_INITIALIZED), plan_buffer(10, 2, 128, VRX_PRODUCED), plan_buffer(2, 2, 128, VRX_PRODUCED),
	plan_image(3, 3, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_PRODUCED), plan_image(11, 4, VRX_PRODUCED),
	plan_buffer(5, 5, 48, VRX_IMPORTED_INITIALIZED), plan_buffer(6, 6, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(7, 7, 128, VRX_IMPORTED_INITIALIZED), plan_buffer(8, 7, 128, VRX_PRODUCED), plan_buffer(9, 7, 128, VRX_PRODUCED)};
	versions[2].previous              = 10;
	versions[9].previous              = 7;
	versions[10].previous             = 8;
	const vrx_plan_buffer_t  rules[]  = {{5, {0, 8, 4}, 0}, {6, {0, 2, 2}, 0}, {7, {1, 64, 64}, 0}, {8, {1, 64, 64}, 0}, {9, {1, 64, 64}, 0}};
	const vrx_attachment_t   colors[] = {plan_color(0, 4), plan_color(4, 11)};
	const vrx_render_group_t render[] = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	vrx_access_t             before[] = {plan_read(5, VRX_ACCESS_VERTEX), plan_read(6, VRX_ACCESS_INDEX), plan_read(8, VRX_ACCESS_STORAGE), plan_read(3, VRX_ACCESS_SAMPLED)};
	vrx_access_t             after[]  = {plan_read(5, VRX_ACCESS_VERTEX), plan_read(3, VRX_ACCESS_SAMPLED)};
	before[0].range                   = plan_range(0, 24);
	after[0].range                    = plan_range(24, 24);
	vrx_access_t zero[]               = {plan_device(1, copy, VRX_READ), plan_device(9, copy, VRX_WRITE)};
	vrx_access_t load[]               = {plan_device(2, false, VRX_READ), plan_device(8, false, VRX_WRITE)};
	vrx_access_t update[]             = {plan_device(1, false, VRX_READ), plan_device(2, false, VRX_WRITE)};
	vrx_access_t effect[]             = {plan_device(1, false, VRX_READ), plan_device(10, false, VRX_WRITE)};
	zero[0].range = effect[0].range = plan_range(128, 128);
	update[0].range                 = plan_range(0, 128);
	const vrx_work_t work[]         = {
    {.id = 8, .render = render, .accesses = before, .access_count = 4},
    {.id = 12, .render = render + 1, .accesses = after, .access_count = 2},
    {.id = 1, .kind = copy ? VRX_WORK_COPY : VRX_WORK_COMPUTE, .accesses = zero, .access_count = 2},
    {.id = 4, .kind = VRX_WORK_COMPUTE, .accesses = load, .access_count = 2},
    {.id = 9, .kind = VRX_WORK_COMPUTE, .accesses = update, .access_count = 2},
    {.id = 11, .kind = VRX_WORK_COMPUTE, .accesses = effect, .access_count = 2, .observable = true}};
	const vrx_logical_phase_t phase   = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
	const vrx_logical_pass_t  pass    = {1, &phase, 1};
	const vrx_edge_t          edge    = {1, 12};
	const vrx_root_t          roots[] = {{VRX_ROOT_EXPORT, 11}, {VRX_ROOT_READBACK, 9}};
	const vrx_root_set_t      set     = {roots, 2};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = PLAN_COUNT(versions), .buffers = rules, .buffer_count = PLAN_COUNT(rules), .work = work, .work_count = PLAN_COUNT(work), .passes = &pass, .pass_count = 1, .edges = &edge, .edge_count = 1, .choices = &set, .choice_count = 1});
}

/* Both groups bind the same three vertices. The overwrite changes only
 * their row, so neither the address nor the final bytes identify a draw. */
static vrx_execution_plan_t *array_overwrite_plan(bool copy)
{
	vrx_version_t versions[]           = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 1, 24, VRX_PRODUCED),
	          plan_buffer(3, 3, 24, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_IMPORTED_INITIALIZED),
	          plan_image(5, 5, VRX_PRODUCED), plan_image(6, 5, VRX_PRODUCED)};
	versions[1].previous               = 1;
	const vrx_plan_buffer_t   rules[]  = {{1, {0, 8, 4}, 0}, {2, {0, 8, 4}, 0}};
	const vrx_attachment_t    colors[] = {plan_color(0, 5), plan_color(5, 6)};
	const vrx_render_group_t  render[] = {{.attachments = colors, .attachment_count = 1}, {.attachments = colors + 1, .attachment_count = 1}};
	const vrx_access_t        before[] = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(4, VRX_ACCESS_SAMPLED)};
	const vrx_access_t        after[]  = {plan_read(2, VRX_ACCESS_VERTEX), plan_read(4, VRX_ACCESS_SAMPLED)};
	const vrx_access_t        write[]  = {plan_device(3, copy, VRX_READ), plan_device(2, copy, VRX_WRITE)};
	const vrx_work_t          work[]   = {{.id = 8, .render = render, .accesses = before, .access_count = 2},
	           {.id = 12, .render = render + 1, .accesses = after, .access_count = 2},
	           {.id = 1, .kind = copy ? VRX_WORK_COPY : VRX_WORK_COMPUTE, .accesses = write, .access_count = 2}};
	const vrx_logical_phase_t phase    = {1, VRX_PHASE_STRICT, (vrx_work_id_t[]){8, 12}, 2};
	const vrx_logical_pass_t  pass     = {1, &phase, 1};
	const vrx_root_t          roots[]  = {{VRX_ROOT_EXPORT, 6}, {VRX_ROOT_READBACK, 2}};
	const vrx_root_set_t      set      = {roots, 2};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = PLAN_COUNT(versions), .buffers = rules, .buffer_count = PLAN_COUNT(rules), .work = work, .work_count = PLAN_COUNT(work), .passes = &pass, .pass_count = 1, .choices = &set, .choice_count = 1});
}

#undef PLAN_COUNT
