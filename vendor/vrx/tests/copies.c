#include "submission.h"
#include "copies.h"
#include "../src/compiler/plan.h"
#include <stdio.h>
#include <string.h>

/* Observe native command order independently of the compiler's copy plan. */
static unsigned       copies, draw_count[4];
static SDL_GPUBuffer *source, *destination;
void SDLCALL          SDL_CopyGPUBufferToBuffer(SDL_GPUCopyPass *pass, const SDL_GPUBufferLocation *src,
         const SDL_GPUBufferLocation *dst, Uint32 size, bool cycle)
{
	assert(pass && !cycle && src->buffer == source && dst->buffer == destination);
	assert(src->offset == dst->offset && size && copies < 4);
	draw_count[copies++] = draws;
}

static bool reverse(void *user, uint32_t count, vrx_compile_job_t job, void *context)
{
	++*(unsigned *)user;
	while (count)
		if (!job(context, --count))
			return false;
	return true;
}

static void rejected(vrx_backend_t *b, vrx_t2cmd_list_t *list, size_t offset, vrx_t2cmd_copy_buffer_t bad)
{
	uint8_t                *ptr = (uint8_t *)list->buffer + offset;
	vrx_t2cmd_copy_buffer_t original;
	memcpy(&original, ptr, sizeof(original));
	memcpy(ptr, &bad, sizeof(bad));
	assert(!vrx_backend_submit(b, list) && gpu.mapped && !copies);
	memcpy(ptr, &original, sizeof(original));
}

enum ordering { INDEPENDENT,
	DIRECT,
	BRIDGE,
	DEAD_END };

static void run(bool reader, enum ordering ordering)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_sdlgpu_views_t *views = vrx_sdlgpu_views(&b);
	views->pipelines += TEST_ARRAY_PIPELINE;
	views->pipeline_count = 1;
	bool boundary         = ordering == DIRECT || ordering == BRIDGE;
	copies = draws          = 0;
	source                  = (SDL_GPUBuffer *)&gpu.buffers[3];
	destination             = (SDL_GPUBuffer *)&gpu.buffers[4];
	vrx_buffer_handle_t src = test_buffer(&b, VRX_BUFFER_VERTEX, 64), dst = test_buffer(&b, VRX_BUFFER_VERTEX, 64);
	vrx_texture_view_t  color  = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_region_t        extent = {.kind = VRX_BUFFER_RANGE, .buffer = {dst, 0, 64}};
	vrx_version_t       v[]    = {
    {.id = 1, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {src, 0, 64}}},
    {.id = 2, .origin = VRX_IMPORTED_INITIALIZED, .extent = extent},
    {.id = 3, .extent = extent, .previous = 2},
    {.id = 4, .extent = extent, .previous = 3},
    {.id = 5, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}}};
	vrx_access_t        uses[] = {transfer(1, VRX_READ, 0, 32), transfer(3, VRX_WRITE, 0, 32),
	       transfer(1, VRX_READ, 32, 32), transfer(4, VRX_WRITE, 32, 32)};
	vrx_logical_draw_t  d[2];
	vrx_attachment_t    a       = {.view = color, .output = 5};
	vrx_work_t          work[]  = {copy_work(2, uses + 2), copy_work(1, uses),
	          {.id = 10, .render = &(vrx_render_group_t){&a, 1, d, 2}}};
	vrx_logical_phase_t phase   = {1, 0, &work[2].id, 1};
	vrx_root_t          roots[] = {{VRX_ROOT_EXPORT, 4}, {VRX_ROOT_PRESENT, 5}};
	/* The first edge combines order with RAW. Only a path continuing
	 * to another live group must block the adjacent copy merge. */
	vrx_edge_t   edges[] = {{1, 3}, {3, 2}, {3, 1}};
	vrx_access_t read    = {.version = 3, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ};
	if (!reader)
		work[2] = (vrx_work_t){.id = 3, .kind = VRX_WORK_COMPUTE, .name = "dead", .accesses = &read, .access_count = 1};
	if (ordering == DIRECT)
		edges[0].after = 2;
	vrx_logical_desc_t desc = {.versions = v, .version_count = 5, .work = work, .work_count = 3, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = reader, .edges = edges, .edge_count = ordering == BRIDGE ? 2 : ordering != INDEPENDENT, .roots = roots, .root_count = reader ? 2 : 1};

	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 2, 512}));
	vrx_t2cmd_list_t list = {0}, parallel = {0};
	if (ordering == BRIDGE) {
		desc.edge_count        = 3;
		vrx_logical_t *logical = vrx_logical_build(&desc);
		assert(logical && !vrx_graph_build(logical));
		char expected[512];
		snprintf(expected, sizeof(expected), "%s", vrx_logical_error());
		assert(strstr(expected, "cycle") && strstr(expected, "dead"));
		vrx_logical_free(logical);
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, &desc));
		assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED) && !strcmp(vrx_logical_error(), expected));
		assert(vrx_backend_cancel(&b));
		desc.edge_count = 2;
	}
	assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, &desc));
	if (reader) {
		for (unsigned i = 0; i < 2; ++i) {
			vrx_geometry_t geometry = {.vertices = extent.buffer, .vertex_stride = 20, .count = 3};
			d[i]                    = (vrx_logical_draw_t){.geometry = geometry, .vertices = 3, .sequence = i, .instance_count = 1};
			assert(vrx_encoder_array(vrx_frame_encoder(&f, 0), (vrx_draw_t){.work = 10, .sequence = i},
			&(vrx_gcmd_array_t){.geometry = geometry, .instance_count = 1}));
		}
	}
	assert(vrx_frame_compile(&f, &list, VRX_COMPILE_REFERENCE));
	assert(list.stats.emitted_copies == 2 && list.stats.requested_copies == 2 && list.stats.transferred_bytes == 64);
	assert(vrx_buffer_release(b.resources, src) && vrx_buffer_release(b.resources, dst) && !gpu.released);
	assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED));
	assert(list.stats.emitted_copies == (reader || boundary ? 2u : 1u) && list.stats.useful_bytes == 64);
	unsigned calls = 0;
	assert(vrx_compile(&f, &parallel, VRX_COMPILE_OPTIMIZED, &(vrx_executor_t){4, &calls, reverse}, (vrx_thresholds_t){0}));
	assert((!reader || calls >= 3) && list.head == parallel.head && !memcmp(list.buffer, parallel.buffer, list.head));
	assert(!vrx_backend_submit(&b, &list) && gpu.mapped);
	size_t                  off = sizeof(vrx_t2cmd_op_t);
	vrx_t2cmd_copy_buffer_t cmd, bad;
	memcpy(&cmd, parallel.buffer + off, sizeof(cmd));
	assert(cmd.op == VRX_T2OP_COPY_BUFFER && cmd.source.id == src.id && cmd.destination.buffer.id == dst.id);
	bad = cmd;
	bad.source_offset += 4;
	rejected(&b, &parallel, off, bad);
	bad = cmd;
	bad.source.id += 256;
	rejected(&b, &parallel, off, bad);
	bad                       = cmd;
	bad.destination.byte_size = reader || boundary ? 64 : 32;
	rejected(&b, &parallel, off, bad);
	if (reader) {
		/* Move the trailing copy ahead of the pass without changing
		 * either address or length, and try omitting it completely. */
		size_t   span  = sizeof(cmd) + 2 * sizeof(vrx_t2cmd_op_t);
		uint8_t *bytes = (uint8_t *)parallel.buffer;
		memcpy(bytes + span, list.buffer + list.head - span, span);
		memcpy(bytes + 2 * span, list.buffer + span, list.head - 2 * span);
		assert(!vrx_backend_submit(&b, &parallel) && gpu.mapped);
		memcpy(bytes, list.buffer, list.head);
		parallel.head -= span;
		assert(!vrx_backend_submit(&b, &parallel) && gpu.mapped);
		parallel.head += span;
		/* Keep both transfers at the same pass number but change the
		 * clear or omit the last draw in the intervening pass. */
		vrx_t2cmd_render_pass_t pass;
		memcpy(&pass, bytes + span, sizeof(pass));
		pass.color.clear[0] = 1;
		memcpy(bytes + span, &pass, sizeof(pass));
		assert(!vrx_backend_submit(&b, &parallel) && gpu.mapped);
		memcpy(bytes, list.buffer, list.head);
		size_t tail = span + sizeof(vrx_t2cmd_op_t);
		parallel.head -= sizeof(vrx_t2cmd_draw_t);
		memcpy(bytes + parallel.head - tail, list.buffer + list.head - tail, tail);
		assert(!vrx_backend_submit(&b, &parallel) && gpu.mapped);
		parallel.head = list.head;
		memcpy(bytes, list.buffer, list.head);
	}
	outcome = reader ? PRESENT : SWAPCHAIN_FAILED;
	assert(vrx_backend_submit(&b, &parallel) && !gpu.released);
	assert(copies == list.stats.emitted_copies && !draw_count[0] && (!reader || draw_count[1] == 2));
	outcome = PRESENT;
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&b, &f);
		assert(vrx_frame_compile(&f, &list, VRX_COMPILE_REFERENCE) && vrx_backend_submit(&b, &list));
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&b) && !gpu.released);
	gpu.fail_wait = false;
	assert(vrx_backend_begin(&b) && gpu.released == 2);
	assert(vrx_backend_cancel(&b));
	vrx_t2cmd_list_free(&list);
	vrx_t2cmd_list_free(&parallel);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

static void invalid_ranges(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 1, 128}));
	vrx_t2cmd_list_t    list = {0};
	vrx_buffer_handle_t dst  = test_buffer(&b, VRX_BUFFER_VERTEX, 8);
	vrx_version_t       v[3];
	vrx_access_t        uses[2];
	vrx_work_t          work = copy_work(1, uses);
	vrx_logical_desc_t  desc = {.versions = v, .version_count = 2, .work = &work, .work_count = 1, .roots = &(vrx_root_t){VRX_ROOT_READBACK, 2}, .root_count = 1};
	enum { TAIL,
		UNALIGNED,
		BEYOND,
		STALE,
		UNOWNED,
		OVERSTATED_ROOT };
	for (unsigned i = TAIL; i <= OVERSTATED_ROOT; ++i) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, &desc));
		vrx_gring_slice_t slice;
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 5, 4}}, &slice));
		memset(slice.cpu_ptr, 0, 5);
		assert(vrx_frame_producer_version(&f, slice.request, 1, v));
		uint32_t size = (uint32_t[]){8, 5, 4, 4, 4, 4}[i];
		v[1]          = (vrx_version_t){.id = 2, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {dst, i == BEYOND ? 8 : 0, size}}};
		if (i == STALE)
			v[1].extent.buffer.buffer.id += 256;
		if (i == UNOWNED)
			v[1].extent.buffer = (vrx_buffer_slice_t){slice.destination.buffer, 8, 4};
		if (i == OVERSTATED_ROOT) {
			v[1].extent.buffer.byte_size = 12;
			v[1].previous                = 3;
			v[2]                         = (vrx_version_t){.id = 3, .origin = VRX_IMPORTED_INITIALIZED, .extent = v[1].extent};
			desc.version_count           = 3;
		}
		uses[0] = transfer(1, VRX_READ, slice.destination.byte_offset, size);
		uses[1] = transfer(2, VRX_WRITE, v[1].extent.buffer.byte_offset, size);
		assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED) && !list.head && *vrx_logical_error());
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	run(true, INDEPENDENT);
	run(false, INDEPENDENT);
	run(false, DIRECT);
	run(false, BRIDGE);
	run(false, DEAD_END);
	invalid_ranges();
}
