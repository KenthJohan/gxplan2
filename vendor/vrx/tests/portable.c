/* Compile and link the full shared path without a native SDK. The device
 * offers offscreen execution only and two instances per physical draw. */
#include <vrx.h>
#include "../src/rendering/backend/internal.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void test_arrays(vrx_backend_t *b);

static char     diagnostic[160];
static bool     target, mapped, fail_wait;
static unsigned buffers, closed, waits, submissions;
static _Alignas(256) unsigned char staging[VRX_FRAMES_IN_FLIGHT][1024];

static uint64_t ticks(void)
{
	static uint64_t tick;
	return ++tick;
}

static bool error(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	vsnprintf(diagnostic, sizeof(diagnostic), format, args);
	va_end(args);
	return false;
}

static bool offscreen(const vrx_backend_state_t *s)
{
	assert(s);
	return target;
}

static void *create(void *context, const vrx_buffer_desc_t *desc, vrx_resource_lifetime_t lifetime)
{
	assert(lifetime == VRX_LIFETIME_FRAME || lifetime == VRX_LIFETIME_PERSISTENT);
	assert(desc->memory == VRX_MEMORY_GPU);
	++buffers;
	return context;
}

static void destroy(void *context, vrx_memory_class_t memory, void *native)
{
	assert(context == native && memory == VRX_MEMORY_GPU && buffers);
	--buffers;
}

static bool create_slots(vrx_backend_t *b)
{
	assert(b->state && b->ring.uploads->limits.staging_bytes == sizeof(staging[0]));
	return true;
}

static void *map(vrx_backend_state_t *s, uint32_t slot)
{
	assert(!mapped && !s->pending[slot]);
	mapped = true;
	return staging[slot];
}

static void unmap(vrx_backend_state_t *s, uint32_t slot)
{
	assert(mapped && s->slot == slot);
	mapped = false;
}

static vrx_submission_t submit(const vrx_backend_t *b, const vrx_validated_frame_t *frame)
{
	assert(!mapped && b->state->slot == frame->slot);
	assert(frame->list->stats.emitted_draws == 1);
	++submissions;
	return VRX_SUBMITTED;
}

static bool wait_slot(vrx_backend_state_t *s, uint32_t slot)
{
	assert(s->pending[slot] && !mapped);
	++waits;
	return !fail_wait;
}

static void close_device(vrx_backend_state_t *s)
{
	assert(s && !buffers && !mapped);
	++closed;
}

static bool pipeline(const void *s, uint32_t id, vrx_pipeline_inputs_t *inputs)
{
	*inputs = (vrx_pipeline_inputs_t){.stride = 8};
	if (id == 1)
		inputs->instances = (vrx_layout_t){1, 64, 64};
	return s && id <= 1;
}

static bool material(const void *context, uint32_t id, vrx_material_views_t *views)
{
	*views = (vrx_material_views_t){0};
	return context && id == 0;
}

static const vrx_backend_ops_t ops = {
.error        = error,
.offscreen    = offscreen,
.create_slots = create_slots,
.map          = map,
.unmap        = unmap,
.submit       = submit,
.wait         = wait_slot,
.close        = close_device};

int main(void)
{
	vrx_backend_state_t s      = {.ops = &ops, .caps = {.offscreen = true, .max_instances_per_draw = 2}, .buffers = {.context = &s, .create = create, .destroy = destroy}, .device = {.clock_ns = ticks, .context = &s, .pipeline = pipeline, .material = material}};
	vrx_frame_limits_t  limits = {1024, 256, 256, 512, 8};
	vrx_renderer_desc_t desc   = {.limits = limits, .max_instances_per_draw = 3};
	assert(!vrx_renderer_open(&s, &desc) && strstr(diagnostic, "device maximum 2"));
	desc.max_instances_per_draw = 0;
	assert(!vrx_renderer_open(&s, &desc) && strstr(diagnostic, "presentation") && closed == 2);
	target = true;
	vrx_backend_t b;
	assert(vrx_backend_open(&b, &s, &limits, 0));
	assert(!vrx_backend_capabilities(&b).presentation && b.max_instances_per_draw == 2);
	b.max_instances_per_draw = 3;
	assert(!vrx_backend_begin(&b) && !mapped && strstr(diagnostic, "max_instances_per_draw"));
	b.max_instances_per_draw = 2;
	test_arrays(&b);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 4, 512}));
	vrx_phase_desc_t phase = {VRX_PHASE_STRICT};
	vrx_pass_desc_t  pass  = {.phases = &phase, .phase_count = 1};
	vrx_t2cmd_list_t list  = {0};

	assert(vrx_backend_begin(&b));
	assert(vrx_frame_begin_graph(&frame, b.resources, &b.ring, (vrx_texture_view_t){0}));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL) && !list.head);
	assert(vrx_backend_submit(&b, &list) && !submissions && !mapped);
	assert(b.outcome == VRX_FRAME_EMPTY);
	vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	for (unsigned selected = 0; selected < 2; ++selected) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.ring, color));
		vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
		assert(vrx_graph_texture(e, 61, color));
		assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 39, .color = {.load = VRX_LOAD, .input = 61, .output = 62}}));
		if (selected)
			assert(vrx_graph_root(e, VRX_ROOT_PRESENT, 62));
		assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
		assert(strstr(vrx_logical_error(), "imported color load") && strstr(vrx_logical_error(), "#39") && strstr(vrx_logical_error(), "version 61"));
		assert(mapped && vrx_backend_cancel(&b));
	}
	for (unsigned j = 0; j < 4; ++j) {
		if (j == 3) {
			fail_wait = true;
			assert(!vrx_backend_begin(&b) && !mapped && waits == 1);
			fail_wait = false;
		}
		assert(vrx_backend_begin(&b) && b.ring.frame_index == j % 3);
		assert(vrx_frame_begin(&frame, b.resources, &b.ring, &(vrx_frame_desc_t){&pass, 1}));
		vrx_gring_slice_t v;
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 32, 4}}, &v));
		memset(v.cpu_ptr, 0, 32);
		vrx_gcmd_array_t draw = {.geometry = {.vertices = v.destination, .vertex_stride = 8, .count = 3}, .instance_count = 2};
		draw.geometry.vertices.byte_offset += 4;
		draw.geometry.vertices.byte_size = 28;
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, j % 2), (vrx_draw_t){0}, &draw));
		assert(vrx_frame_compile(&frame, &list, j % 2 ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED, NULL));
		assert(!list.stats.declared_groups && !list.stats.live_groups);
		/* The draw still fits, but the full binding would consume a gap. */
		bool checked = false;
		for (size_t cursor = 0; cursor < list.head;) {
			uint32_t op;
			memcpy(&op, list.buffer + cursor, sizeof(op));
			if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
				vrx_t2cmd_bind_buffer_t cmd;
				uint8_t                *bytes = (uint8_t *)list.buffer + cursor;
				memcpy(&cmd, bytes, sizeof(cmd));
				++cmd.slice.byte_size;
				memcpy(bytes, &cmd, sizeof(cmd));
				assert(!vrx_backend_submit(&b, &list) && mapped && strstr(diagnostic, "vertex buffer"));
				assert(b.outcome == VRX_FRAME_FAILED);
				checked = true;
				--cmd.slice.byte_size;
				memcpy(bytes, &cmd, sizeof(cmd));
				break;
			}
			cursor += vrx_t2_op_size(op);
		}
		assert(checked && vrx_backend_submit(&b, &list));
		assert(b.outcome == VRX_FRAME_SUBMITTED);
		assert(list.stats.compile_ns && list.stats.compile_ns < b.cpu_frame_ns);
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&b) && closed == 3 && waits == 5 && submissions == 4);
}
