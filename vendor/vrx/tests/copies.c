#include "submission.h"
#include "../src/rendering/compiler/plan.h"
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
	vrx_texture_view_t  color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_frame_t         f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 2, 512}));
	vrx_t2cmd_list_t list = {0}, parallel = {0};
	for (int cycle = ordering == BRIDGE; cycle >= 0; --cycle) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, color));
		vrx_encoder_t e = vrx_frame_encoder(&f, 0);
		assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){src, 0, 64}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_buffer(e, 2, (vrx_buffer_slice_t){dst, 0, 64}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_replace(e, 4, 3) && vrx_graph_replace(e, 3, 2));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 2, .source = 1, .destination = 4, .read = {32, 32}, .write = {32, 32}}));
		assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 3, .read = {0, 32}, .write = {0, 32}}));
		vrx_work_id_t id = reader ? 10 : 3;
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = id, .color.output = 5, .name = reader ? NULL : "dead"}));
		for (unsigned i = 0; i < (reader ? 2u : 1u); i++)
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = id, .bindings = {.sequence = i, .vertex_stride = 20}, .vertices = 3}));
		assert(vrx_graph_root(e, VRX_ROOT_EXPORT, 4));
		if (reader)
			assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 5));
		if (ordering != INDEPENDENT)
			assert(vrx_graph_edge(e, 1, ordering == DIRECT ? 2 : 3));
		if (ordering == BRIDGE)
			assert(vrx_graph_edge(e, 3, 2));
		if (cycle) {
			assert(vrx_graph_edge(e, 3, 1));
			assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL));
			assert(strstr(vrx_logical_error(), "cycle") && strstr(vrx_logical_error(), "dead"));
			assert(vrx_backend_cancel(&b));
		}
	}
	assert(vrx_frame_compile(&f, &list, VRX_COMPILE_REFERENCE, NULL));
	assert(list.stats.declared_groups == 3 && list.stats.live_groups == 2 + (unsigned)reader);
	assert(list.stats.emitted_copies == 2 && list.stats.requested_copies == 2 && list.stats.transferred_bytes == 64);
	assert(vrx_buffer_release(b.resources, src) && vrx_buffer_release(b.resources, dst) && !gpu.released);
	assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(list.stats.declared_groups == 3 && list.stats.live_groups == 2 + (unsigned)reader);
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
		assert(vrx_frame_compile(&f, &list, VRX_COMPILE_REFERENCE, NULL) && vrx_backend_submit(&b, &list));
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&b) && !gpu.released);
	gpu.fail_wait = false;
	assert(vrx_backend_begin(&b) && gpu.released == 2);
	assert(vrx_backend_cancel(&b));
	vrx_t2cmd_list_fini(&list);
	vrx_t2cmd_list_fini(&parallel);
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
	enum { TAIL,
		UNALIGNED,
		BEYOND,
		STALE,
		UNOWNED,
		OVERSTATED_ROOT };
	for (unsigned i = TAIL; i <= OVERSTATED_ROOT; i++) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&f, b.resources, &b.ring, (vrx_texture_view_t){0}));
		vrx_encoder_t e    = vrx_frame_encoder(&f, 0);
		void         *data = vrx_graph_alloc(e, 1, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 5, 4}});
		assert(data);
		memset(data, 0, 5);
		vrx_buffer_slice_t output = {dst, i == BEYOND ? 8 : 0, i == OVERSTATED_ROOT ? 12 : 8};
		if (i == STALE || i == UNOWNED) {
			if (i == STALE)
				output.buffer.id += 256;
			else
				output.buffer = b.ring.uploads->buffers[VRX_FRAME_VERTEX];
			assert(!vrx_graph_buffer(e, 2, output, VRX_PRODUCED));
		} else {
			assert(vrx_graph_buffer(e, 3, output, VRX_IMPORTED_INITIALIZED));
			assert(vrx_graph_replace(e, 2, 3));
			uint32_t size = i == TAIL ? 8 : i == UNALIGNED ? 5 :
			                                                 4;
			assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 2, .read.size = size, .write.size = size}));
			assert(vrx_graph_root(e, VRX_ROOT_READBACK, 2));
			assert(!vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED, NULL) && !list.head && *vrx_logical_error());
		}
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_fini(&list);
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
