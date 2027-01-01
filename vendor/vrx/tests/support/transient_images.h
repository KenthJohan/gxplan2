#pragma once
#include "../../src/rendering/resources/transient.h"
#include <inttypes.h>
#include <stdio.h>

/* Two readers consume 2 before 5 can reuse it. The copy to 6 is the
 * last internal reader of 3, but 7 must not clobber that export.
 * 12 intervenes between the clear and load on 11. Only 12 can back 14. */
static vrx_execution_plan_t *transient_plan(bool independent)
{
	vrx_version_t     v[19];
	vrx_plan_buffer_t rules[10];
	for (unsigned i = 0; i < 9; i++) {
		v[i]     = plan_buffer(i + 1, i + 1, i == 7 ? 24 : 256, i == 0 || i == 8 ? VRX_IMPORTED_INITIALIZED : VRX_PRODUCED);
		rules[i] = (vrx_plan_buffer_t){.version = i + 1, .length_parameter = i == 7 ? 0 : 1};
	}
	rules[7].layout        = (vrx_layout_t){0, 8, 4};
	const unsigned slots[] = {11, 12, 13, 14, 11, 11, 17, 14};
	for (unsigned i = 0; i < 8; i++)
		v[9 + i] = plan_image(i + 11, slots[i], i == 6 ? VRX_IMPORTED_INITIALIZED : VRX_PRODUCED);
	v[17]                   = plan_buffer(19, 19, 24, VRX_PRODUCED);
	v[18]                   = plan_image(20, 20, VRX_PRODUCED);
	rules[9]                = (vrx_plan_buffer_t){.version = 19, .layout = {0, 8, 4}};
	vrx_transient_t owned[] = {{.slot = 2}, {.slot = 3}, {.slot = 4}, {.slot = 5}, {.slot = 6}, {.slot = 7}, {.slot = 8},
	{.slot = 11, .width = SIDE, .height = SIDE}, {.slot = 12, .width = SIDE, .height = SIDE},
	{.slot = 13, .width = SIDE, .height = SIDE}, {.slot = 14, .width = SIDE, .height = SIDE}, {.slot = 19}, {.slot = 20, .width = SIDE, .height = SIDE}};
	vrx_work_t      work[16];
	vrx_access_t    uses[7][2];
	const unsigned  src[] = {1, 2, 2, 9, 3, 9, 1};
	for (unsigned i = 0; i < 7; i++) {
		bool copy  = i == 4 || i == 6;
		uses[i][0] = plan_device(src[i], copy, VRX_READ);
		uses[i][1] = plan_device(i + 2, copy, VRX_WRITE);
		work[i]    = (vrx_work_t){.id = i + 1, .kind = copy ? VRX_WORK_COPY : VRX_WORK_COMPUTE, .accesses = uses[i], .access_count = 2};
	}
	uses[6][0].range          = plan_range(0, 24);
	vrx_attachment_t colors[] = {plan_color(0, 11), plan_color(0, 12), plan_color(11, 15), plan_color(15, 16), plan_color(0, 13), plan_color(0, 14), plan_color(14, 18)};
	colors[0].clear[0]        = 1;
	colors[0].clear[2]        = 0;
	colors[1].clear[1]        = 1;
	vrx_render_group_t render[7];
	vrx_work_id_t      groups[8];
	for (unsigned i = 0; i < 7; i++) {
		render[i]   = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		groups[i]   = i + 8;
		work[i + 7] = (vrx_work_t){.id = i + 8, .render = render + i, .observable = i == 1 || i == 4};
	}
	const vrx_access_t reads[] = {plan_read(8, VRX_ACCESS_VERTEX), plan_read(17, VRX_ACCESS_SAMPLED)};
	work[12].accesses          = reads;
	work[12].access_count      = 2;
	/* The last producer and its vertex consumer are both culled. */
	vrx_access_t             dead_copy[] = {uses[6][0], plan_device(19, true, VRX_WRITE)};
	const vrx_access_t       dead_read   = plan_read(19, VRX_ACCESS_VERTEX);
	const vrx_attachment_t   dead_color  = plan_color(0, 20);
	const vrx_render_group_t dead_render = {.attachments = &dead_color, .attachment_count = 1};
	work[14]                             = (vrx_work_t){.id = 15, .kind = VRX_WORK_COPY, .accesses = dead_copy, .access_count = 2};
	work[15]                             = (vrx_work_t){.id = 16, .render = &dead_render, .accesses = &dead_read, .access_count = 1};
	groups[7]                            = 16;
	const vrx_logical_phase_t phase      = {1, VRX_PHASE_STRICT, groups, 8};
	const vrx_logical_pass_t  pass       = {1, &phase, 1};
	vrx_root_t                roots[]    = {{VRX_ROOT_EXPORT, 3}, {VRX_ROOT_READBACK, 4}, {VRX_ROOT_EXPORT, 5}, {VRX_ROOT_READBACK, 6}, {VRX_ROOT_EXPORT, 7}, {VRX_ROOT_EXPORT, 16}, {VRX_ROOT_READBACK, 18}};
	const vrx_root_set_t      choices[]  = {{roots, 7}, {0}};
	vrx_graph_definition_t    d          = {.versions = v, .version_count = SDL_arraysize(v), .buffers = rules, .buffer_count = SDL_arraysize(rules), .work = work, .work_count = SDL_arraysize(work), .passes = &pass, .pass_count = 1, .choices = choices, .choice_count = 2, .transients = owned, .transient_count = SDL_arraysize(owned), .disable_pooling = independent};
	vrx_execution_plan_t     *p          = vrx_plan_compile(&d);
	if (!p)
		fprintf(stderr, "transient plan failed %s\n", vrx_logical_error());
	assert(p);
	vrx_plan_frame_t           f = vrx_plan_frame_acquire(p, 0);
	const vrx_transient_use_t *u = f.schedule->transients;
	assert(u[0].first == 1 && u[0].last == 3 && u[1].last == 15 && u[3].first == 4);
	assert(u[6].last == (MERGE_PASSES ? 14u : 13u));
	assert(u[7].first == 8 && u[7].last == 15 && u[8].first == 9 && u[8].last == 9);
	vrx_plan_frame_release(&f);
	roots[5].kind = VRX_ROOT_PRESENT;
	assert(!vrx_plan_compile(&d));
	roots[5].kind = VRX_ROOT_EXPORT;
	owned[0].slot = 1;
	assert(!vrx_plan_compile(&d));
	owned[0].slot = 3;
	assert(!vrx_plan_compile(&d));
	owned[0].slot   = 2;
	colors[2].input = 12;
	assert(!vrx_plan_compile(&d));
	return p;
}

typedef struct {
	vrx_output_t images[2], buffers[5];
	uint32_t     first[64], second[64];
	unsigned     bytes;
} transient_result_t;

static void read_color(SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, vrx_output_t key, uint8_t *pixels)
{
	if (device) {
		SDL_GPUTexture *image = vrx_sdlgpu_output(key).image;
		assert(image && !vrx_vulkan_output(key).image);
		download_sdl(device, image, download, pixels);
	} else {
		test_images_t t        = images;
		t.context.target.image = vrx_vulkan_output(key).image;
		assert(t.context.target.image && !vrx_sdlgpu_output(key).image);
		test_download(&t, pixels);
	}
}

static void verify_transient(SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, const transient_result_t *result, uint8_t *reference, bool independent)
{
	for (unsigned i = 0; i < 5; i++) {
		vrx_output_t   key    = result->buffers[i];
		SDL_GPUBuffer *buffer = vrx_sdlgpu_output(key).buffer;
		VkBuffer       vk     = vrx_vulkan_output(key).buffer;
		assert(device ? buffer && !vk : vk && !buffer);
		check_native_bytes(device, download, buffer, vk, (vrx_buffer_slice_t){.byte_size = result->bytes}, i == 2 || i == 4 ? result->second : result->first);
	}
	uint8_t pixels[BYTES];
	read_color(device, download, result->images[0], pixels);
	for (unsigned i = 0; i < BYTES; i += 4)
		assert(!memcmp(pixels + i, (uint8_t[]){255, 0, 0, 255}, 4));
	read_color(device, download, result->images[1], pixels);
	unsigned drawn = 0;
	for (unsigned i = 0; i < BYTES; i += 4) {
		if (!memcmp(pixels + i, (uint8_t[]){0, 0, 255, 255}, 4))
			continue;
		assert(!memcmp(pixels + i, (uint8_t[]){255, 255, 0, 255}, 4));
		drawn++;
	}
	assert(drawn);
	if (independent)
		memcpy(reference, pixels, BYTES);
	else
		assert(!memcmp(reference, pixels, BYTES));
}

/* Insert an extra vertex bind immediately before the correct one. The
 * selected draw would still match. The unbacked bind itself must fail. */
static void reject_culled_binding(vrx_renderer_t *r, const vrx_transient_binding_t *dead)
{
	assert(!dead->native);
	const vrx_t2cmd_list_t *list = &r->commands;
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, list->buffer + pos, sizeof(op));
		if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t extra;
			memcpy(&extra, list->buffer + pos, sizeof(extra));
			extra.slice.buffer = dead->buffer.handle;
			uint8_t *copy      = malloc(list->head + sizeof(extra));
			assert(copy);
			memcpy(copy, list->buffer, pos);
			memcpy(copy + pos, &extra, sizeof(extra));
			memcpy(copy + pos + sizeof(extra), list->buffer + pos, list->head - pos);
			reject_commands(r, copy, list->head + sizeof(extra));
			assert(strstr(SDL_GetError(), "vertex buffer binding"));
			free(copy);
			return;
		}
		pos += vrx_t2_op_size(op);
	}
	abort();
}

static void reject_transient_target(vrx_renderer_t *r)
{
	const vrx_t2cmd_list_t *list  = &r->commands;
	uint8_t                *bytes = malloc(list->head);
	assert(bytes);
	memcpy(bytes, list->buffer, list->head);
	for (size_t pos = 0; pos < list->head;) {
		uint32_t op;
		memcpy(&op, bytes + pos, sizeof(op));
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			uint32_t other = 9;
			memcpy(bytes + pos + offsetof(vrx_t2cmd_render_pass_t, target), &other, sizeof(other));
			reject_commands(r, bytes, list->head);
			free(bytes);
			return;
		}
		pos += vrx_t2_op_size(op);
	}
	abort();
}

static void transient_images(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, vrx_material_handle_t material, vrx_pipeline_handle_t pipeline, vrx_compile_mode_t mode)
{
	vrx_compute_handle_t compute;
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){buffer_code, sizeof(buffer_code), 1, 1}, &compute));
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, material, &red_pair));
	const unsigned sizes[] = {128, 64, 256, 256, 64, 128, 64, 128, 256};
	uint8_t        reference[SDL_arraysize(sizes)][BYTES];
	for (unsigned policy = 0; policy < 2; policy++) {
		bool                  independent = policy == 0;
		vrx_execution_plan_t *plan        = transient_plan(independent);
		transient_result_t    results[3]  = {0};
		unsigned              capacity[3] = {0}, previous_side[3] = {0}, bound[3] = {0};
		for (unsigned i = 0; i < SDL_arraysize(sizes); i++) {
			transient_result_t *result = results + i % 3;
			assert(vrx_renderer_begin_plan(r, plan, 0, (vrx_texture_view_t){0}));
			vrx_encoder_t e = vrx_renderer_encoder(r, 0);
			assert(!vrx_transient_output(result->images[0]));
			unsigned n = sizes[i], side = i == 3 ? 32 : 16;
			result->bytes = n;
			for (unsigned j = 0; j < n / 4; j++) {
				result->first[j]  = 1000 * i + j;
				result->second[j] = ~result->first[j];
			}
			float row = i % 3;
			memcpy(result->first, (float[]){0, row, 1, row, 2, row}, 24);
			for (unsigned j = 0; j < 2; j++) {
				void *dst = vrx_graph_alloc(e, j ? 9 : 1, &(vrx_allocation_t){VRX_ALLOC_STORAGE, n / 4, {0, 4, 4}});
				assert(dst);
				memcpy(dst, j ? result->second : result->first, n);
			}
			for (unsigned j = 2; j <= 7; j++) {
				assert(vrx_plan_resize(e, j, n, 0));
				if (j != 6)
					assert(vrx_plan_dispatch(e, j - 1, (vrx_dispatch_t){compute, {n / 4, 1, 1}}));
			}
			assert(vrx_plan_resize(e, 13, side, side));
			assert(vrx_graph_texture(e, 17, red_pair.views[0]));
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 13, .vertices = 8, .instance_count = 2, .model = {[5] = 1}, .bindings = {.pipeline = pipeline, .material = material, .samples = (vrx_version_id_t[]){17, 17}, .sample_count = 2}}));
			for (unsigned j = 0; j < 5; j++)
				result->buffers[j] = vrx_plan_output(e, j + 3);
			result->images[0] = vrx_plan_output(e, 11);
			result->images[1] = vrx_plan_output(e, 14);
			vrx_output_t temp = vrx_plan_output(e, 12);
			assert(!vrx_transient_output(result->images[0]));
			if (!vrx_renderer_compile(r)) {
				fprintf(stderr, "transient compile failed %s %s\n", vrx_logical_error(), SDL_GetError());
				abort();
			}
			if (!i)
				reject_transient_target(r);
			vrx_transient_stats_t stats = r->commands.stats.transient;
			assert(stats.peak_live == 5 * n + 24 + 2 * BYTES);
			/* Independently account for the five surviving data buffers, vertex
			 * input, two large images and one exact-size scratch image per slot.
			 * The unpooled control additionally backs 2 and 12 separately. */
			unsigned slot = i % 3, data = independent ? 6 : 5, large = independent ? 3 : 2;
			bool     cold = independent || !capacity[slot], grow = cold || n > capacity[slot];
			bool     replace = cold || side != previous_side[slot];
			if (grow)
				capacity[slot] = n;
			previous_side[slot] = side;
			bound[slot]         = data * capacity[slot] + 24 + large * BYTES + 4 * side * side;
			assert(stats.bound == bound[slot] && stats.retained == bound[0] + bound[1] + bound[2]);
			assert(stats.allocated == grow * data * n + cold * (24 + large * BYTES) + replace * 4 * side * side);
			assert(stats.misses == grow * data + cold * (1 + large) + replace);
			assert(stats.hits + stats.misses == 11 && stats.aliases == (!independent && !device));
			const vrx_transient_binding_t *b = vrx_registry_transients(r->backend.resources, r->backend.state->slot)->bindings;
			if (!i)
				reject_culled_binding(r, b + 11);
			assert((b[0].native == b[3].native) == !independent);
			assert(b[0].native != b[1].native && b[0].native != b[2].native && b[1].native != b[5].native);
			assert(b[7].native != b[8].native && b[9].native != b[8].native);
			if (device)
				assert((b[8].native == b[10].native) == !independent);
			else
				assert((((vkx_color_t *)b[8].native)->memory == ((vkx_color_t *)b[10].native)->memory) == !independent);
			assert(vrx_renderer_submit(r) && !vrx_transient_output(temp));
			printf("transient,%s,%d,%d,%d,%u,%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%u,%u\n",
			device ? "sdl" : "vulkan", MERGE_PASSES, mode, !independent, i, n, side, stats.peak_live, stats.bound, stats.allocated, stats.retained, stats.hits, stats.misses, stats.aliases);
			if (i % 3 == 2)
				for (unsigned j = 0; j < 3; j++)
					verify_transient(device, download, results + j, reference[i - 2 + j], independent);
		}
		vrx_plan_release(plan);
		if (independent) {
			/* Retire all three controls before measuring the pool's first allocation. */
			for (unsigned j = 0; j < VRX_FRAMES_IN_FLIGHT; j++) {
				vrx_texture_view_t view = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
				assert(vrx_renderer_begin_graph(r, view));
				vrx_encoder_t e = vrx_renderer_encoder(r, 0);
				assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .color.output = 1, .observable = true}));
				assert(vrx_renderer_end(r) && !vrx_transient_output(results[j].images[0]));
			}
		}
	}
	assert(vrx_renderer_release_compute(r, compute));
}
