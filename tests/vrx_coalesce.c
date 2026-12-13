/* Private compiler unit test. The public linear allocator cannot itself
 * produce overlapping reservations or multiple sources in one interval. */
#include "../vendor/vrx/src/compiler/coalesce.h"
#include "../vendor/vrx/src/resources/upload.h"
#include <assert.h>
#include <string.h>

static vrx_t2cmd_upload_buffer_t copy(uint32_t src, uint32_t dst, uint32_t size)
{
	return (vrx_t2cmd_upload_buffer_t){VRX_T2OP_UPLOAD_BUFFER, src, 2, {{3}, dst, size}};
}

static void separate(vrx_t2cmd_upload_buffer_t a, vrx_t2cmd_upload_buffer_t b)
{
	vrx_t2cmd_upload_buffer_t original = a;
	assert(!vrx_coalesce_upload(&a, &b));
	assert(!memcmp(&a, &original, sizeof(a)));
}

int main(void)
{
	vrx_t2cmd_upload_buffer_t a = copy(8, 16, 8), b = copy(16, 24, 4);
	separate(a, copy(20, 24, 4));
	separate(a, copy(16, 28, 4));
	separate(a, copy(12, 24, 4));
	separate(a, copy(16, 20, 4));
	separate(a, copy(4, 24, 4));
	separate(a, copy(16, 12, 4));
	separate(a, copy(16, 24, 2));
	separate(a, copy(16, 24, 0));
	separate(copy(2, 0, 4), copy(6, 4, 4));
	separate(copy(0, 2, 4), copy(4, 6, 4));
	separate(copy(UINT32_MAX - 3, 0, 4), copy(0, 4, 4));
	separate(copy(0, UINT32_MAX - 7, 4), copy(4, UINT32_MAX - 3, 4));
	b.source_generation++;
	separate(a, b);
	b.source_generation--;
	b.destination.buffer.id++;
	separate(a, b);
	b.destination.buffer.id--;
	assert(vrx_coalesce_upload(&a, &b));
	assert(a.source_offset == 8 && a.destination.byte_offset == 16 && a.destination.byte_size == 12);

	/* The second write overwrites half of the first. Its contiguous
	 * successor may extend it, while the first must execute separately. */
	vrx_upload_request_t writes[] = {
	{VRX_FRAME_VERTEX, 0, 0, 8},
	{VRX_FRAME_VERTEX, 8, 4, 4},
	{VRX_FRAME_VERTEX, 12, 8, 4},
	};
	vrx_upload_plan_t     plan     = {.used.count = 3, .requests = writes, .buffers = {{3}}, .state = VRX_FROZEN};
	vrx_gring_allocator_t ring     = {.generation = 2, .uploads = &plan};
	const uint32_t        source[] = {1, 2, 3, 4};
	for (int mode = VRX_COMPILE_OPTIMIZED; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		uint32_t                  cursor = 0, copies = 0, destination[3] = {0};
		vrx_t2cmd_upload_buffer_t cmd;
		while (vrx_next_upload(&ring, mode, &cursor, &cmd)) {
			assert(cmd.destination.byte_size == (copies && mode == VRX_COMPILE_REFERENCE ? 4u : 8u));
			memcpy(destination + cmd.destination.byte_offset / 4,
			source + cmd.source_offset / 4, cmd.destination.byte_size);
			++copies;
		}
		assert(copies == (mode == VRX_COMPILE_OPTIMIZED ? 2u : 3u));
		assert(destination[0] == 1 && destination[1] == 3 && destination[2] == 4);
	}
	/* Stable bucketing may move an independent index write but never
	 * the overlapping vertex writes past each other. */
	vrx_upload_request_t mixed[] = {writes[0], {VRX_FRAME_INDEX, 16, 0, 4}, writes[1], writes[2]};
	uint32_t             order[4];
	plan = (vrx_upload_plan_t){.partitioned = true, .buffers = {{3}, {4}}, .requests = mixed, .order = order, .producers = {.count = 4, .destination = {12, 4, 0}}, .state = VRX_SEALED};
	vrx_uploads_rollback(&plan);
	assert(vrx_uploads_freeze(&plan, true));
	assert(plan.ordered == 4 && !memcmp(order, (uint32_t[]){0, 2, 3, 1}, sizeof(order)));
	uint32_t cursor = 0;
	assert(vrx_next_upload(&ring, VRX_COMPILE_OPTIMIZED, &cursor, &a) && a.destination.byte_size == 8);
	assert(vrx_next_upload(&ring, VRX_COMPILE_OPTIMIZED, &cursor, &b) && b.destination.byte_offset == 4 && b.destination.byte_size == 8);
	assert(vrx_next_upload(&ring, VRX_COMPILE_OPTIMIZED, &cursor, &a) && a.destination.buffer.id == 4);
	assert(cursor == 4);
	return 0;
}
