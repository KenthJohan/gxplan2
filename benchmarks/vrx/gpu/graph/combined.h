#pragma once
#include "resources/transient.h"

/* The first copy feeds an observable draw. Both its vertex buffer and
 * its target die before the second copy and three compatible groups.
 * The final vertices and image stay live through readback. */
enum { SOURCE = 1,
	INDEX     = 3,
	MODEL     = 5,
	GENERATED = 7,
	IMAGE     = 9 };
enum { ALL,
	EFFECT,
	EMPTY };
static vrx_execution_plan_t *combined_plan(bool independent, bool observable_effect)
{
	vrx_version_t       v[12];
	vrx_plan_buffer_t   rules[8];
	vrx_transient_t     owned[] = {{.slot = GENERATED}, {.slot = GENERATED + 1},
	    {.slot = IMAGE, .width = SIDE, .height = SIDE}, {.slot = IMAGE + 1, .width = SIDE, .height = SIDE}};
	vrx_work_t          work[6];
	vrx_access_t        copies[2][2], draws[4][3];
	vrx_render_group_t  render[4];
	vrx_attachment_t    colors[4];
	vrx_logical_phase_t phases[4];
	vrx_logical_pass_t  passes[4];
	for (unsigned j = 0; j < 2; j++) {
		v[j]         = plan_buffer(SOURCE + j, SOURCE + j, 24, VRX_IMPORTED_INITIALIZED);
		v[2 + j]     = plan_buffer(INDEX + j, INDEX + j, 8, VRX_IMPORTED_INITIALIZED);
		v[4 + j]     = plan_buffer(MODEL + j, MODEL + j, 128, VRX_IMPORTED_INITIALIZED);
		v[6 + j]     = plan_buffer(GENERATED + j, GENERATED + j, 24, VRX_PRODUCED);
		rules[j]     = (vrx_plan_buffer_t){SOURCE + j, {0, 8, 4}, 0};
		rules[2 + j] = (vrx_plan_buffer_t){INDEX + j, {0, 2, 2}, 0};
		rules[4 + j] = (vrx_plan_buffer_t){MODEL + j, {1, 64, 64}, 0};
		rules[6 + j] = (vrx_plan_buffer_t){GENERATED + j, {0, 8, 4}, 0};
		copies[j][0] = plan_device(SOURCE + j, true, VRX_READ);
		copies[j][1] = plan_device(GENERATED + j, true, VRX_WRITE);
		work[2 * j]  = (vrx_work_t){.id = 2 * j + 1, .kind = VRX_WORK_COPY, .accesses = copies[j], .access_count = 2};
	}
	for (unsigned i = 0; i < 4; i++) {
		unsigned j = i != 0, k = i ? i + 2 : 1;
		v[8 + i]    = plan_image(IMAGE + i, IMAGE + j, VRX_PRODUCED);
		colors[i]   = plan_color(i > 1 ? IMAGE + i - 1 : 0, IMAGE + i);
		render[i]   = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		draws[i][0] = plan_read(GENERATED + j, VRX_ACCESS_VERTEX);
		draws[i][1] = plan_read(INDEX + i / 2, VRX_ACCESS_INDEX);
		draws[i][2] = plan_read(MODEL + i / 2, VRX_ACCESS_STORAGE);
		work[k]     = (vrx_work_t){.id = k + 1, .render = render + i, .observable = observable_effect && i == 0, .accesses = draws[i], .access_count = 3};
		phases[i]   = (vrx_logical_phase_t){i + 1, VRX_PHASE_STRICT, &work[k].id, 1};
		passes[i]   = (vrx_logical_pass_t){i + 1, phases + i, 1};
	}
	const vrx_root_t     roots[]   = {{VRX_ROOT_EXPORT, IMAGE + 3}, {VRX_ROOT_READBACK, GENERATED + 1}};
	const vrx_root_set_t choices[] = {{roots, 2}, {0}};
	const vrx_edge_t     edge      = {2, 3};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 12, .buffers = rules, .buffer_count = 8, .work = work, .work_count = 6, .passes = passes, .pass_count = 4, .edges = &edge, .edge_count = 1, .choices = choices, .choice_count = 2, .transients = owned, .transient_count = 4, .disable_pooling = independent});
}

typedef struct {
	vrx_output_t image, buffer;
	float        triangle[6];
} output_t;

static void record_combined(vrx_execution_plan_t *plan, unsigned scene, bool adaptive, unsigned frame, output_t *out, bool audit)
{
	assert(vrx_renderer_begin_plan(r, plan, scene != ALL, (vrx_texture_view_t){0}));
	vrx_encoder_t e = vrx_renderer_encoder(r, 0);
	if (audit && frame >= 3)
		assert(!vrx_transient_output(out->image) && !vrx_transient_output(out->buffer));
	if (adaptive)
		assert(vrx_partition_uploads(&r->backend.ring, (uint32_t[]){48, 16, 256}, true) == VRX_QUOTA_ACCEPTED);
	for (unsigned j = 0; j < 2; j++) {
		float *v   = vrx_graph_alloc(e, SOURCE + j, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 3, {0, 8, 4}});
		void  *idx = vrx_graph_alloc(e, INDEX + j, &(vrx_allocation_t){VRX_ALLOC_INDEX, 4, {0, 2, 2}});
		float *m   = vrx_graph_alloc(e, MODEL + j, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}});
		assert(v && idx && m);
		float shift = j ? (frame & 1 ? -.125f : .125f) : -.25f;
		for (unsigned i = 0; i < 6; i++)
			v[i] = points[i] + ((i & 1) ? 0 : shift);
		if (j)
			memcpy(out->triangle, v, 24);
		memcpy(idx, (uint16_t[]){0, 1, 2, 0}, 8);
		memset(m, 0, 128);
		for (unsigned k = 0; k < 2; k++) {
			m[16 * k]      = 1;
			m[16 * k + 12] = ((int)(2 * j + k) - 2) * .25f;
		}
	}
	/* Consumer order deliberately disagrees with the schedule. */
	for (unsigned n = 4; n; n--) {
		unsigned i = n - 1;
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = i ? i + 3 : 2,
		                                 .bindings                  = {.pipeline = indexed, .material = materials[0], .flags = i == 0 && scene != EMPTY ? VRX_SIDE_EFFECT : 0},
		                                 .mesh                      = {GENERATED + (i != 0), INDEX + i / 2},
		                                 .index_range.count         = 3,
		                                 .instances                 = MODEL + i / 2,
		                                 .instance_range            = {i % 2, 1}}));
	}
	out->image  = vrx_plan_output(e, IMAGE + 1);
	out->buffer = vrx_plan_output(e, GENERATED + 1);
}

static void check_schedule(unsigned scene)
{
	const vrx_upload_plan_t *p = r->backend.ring.uploads;
	assert(p->operation_count == (scene == ALL ? 6u : scene == EFFECT ? 2u :
	                                                                    0u));
	for (unsigned i = 0; i < p->operation_count; i++) {
		const vrx_operation_t *op = p->operations + i;
		if (i == 0 || i == 2)
			assert(op->kind == VRX_WORK_COPY && op->copy.source.byte_size == 24);
		else
			assert(op->kind == VRX_WORK_RENDER && op->render.work == i + 1 && op->render.draws == 1);
	}
}

static void check_combined(const output_t *out, unsigned scene, FILE *pixels)
{
	if (scene != ALL) {
		assert(!vrx_sdlgpu_output(out->image).image && !vrx_vulkan_output(out->image).image);
		assert(!vrx_sdlgpu_output(out->buffer).buffer && !vrx_vulkan_output(out->buffer).buffer);
		return;
	}
	check_native_bytes(device, download, vrx_sdlgpu_output(out->buffer).buffer, vrx_vulkan_output(out->buffer).buffer,
	(vrx_buffer_slice_t){.byte_size = 24}, out->triangle);
	uint8_t data[BYTES];
	if (device)
		download_sdl(device, vrx_sdlgpu_output(out->image).image, download, data);
	else {
		test_images_t t        = images;
		t.context.target.image = vrx_vulkan_output(out->image).image;
		test_download(&t, data);
	}
	unsigned green = 0;
	for (unsigned i = 0; i < BYTES; i += 4) {
		assert(!data[i] && data[i + 3] == 255 && data[i + 1] + data[i + 2] == 255 && (data[i + 1] == 0 || data[i + 1] == 255));
		green += data[i + 1] == 255;
	}
	assert(green == 96 && fwrite(data, BYTES, 1, pixels) == 1);
}
