/* Private compiler unit test. The public linear allocator cannot itself
 * produce overlapping reservations or multiple sources in one interval. */
#include "../src/rendering/compiler/coalesce.h"
#include "../src/rendering/resources/upload.h"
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
	vrx_upload_plan_t     plan     = {.producers.count = 3, .used.count = 3, .requests = writes, .buffers = {{3}}, .state = VRX_FROZEN};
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
	/* The generated suffix has variable table lengths. An alignment
	 * gap on either side keeps the entire suffix separate. */
	for (unsigned gap = 0; gap < 4; gap++) {
		vrx_upload_request_t requests[] = {
		{VRX_FRAME_STORAGE, gap & 1 ? 0 : 4, gap & 2 ? 0 : 4, 9},
		{VRX_FRAME_STORAGE, 16, 16, 16},
		{VRX_FRAME_STORAGE, 32, 32, 48},
		{VRX_FRAME_STORAGE, 80, 80, 32}};
		plan   = (vrx_upload_plan_t){.buffers = {{0}, {0}, {5}}, .requests = requests, .producers = {.count = 1, .useful = 9}, .used = {.count = 4, .useful = 105}, .table_count = 3, .table_bytes = 96, .state = VRX_FROZEN};
		cursor = 0;
		assert(vrx_next_upload(&ring, VRX_COMPILE_OPTIMIZED, &cursor, &a));
		if (gap) {
			assert(cursor == 1 && a.destination.byte_size == 12);
			assert(vrx_next_upload(&ring, VRX_COMPILE_OPTIMIZED, &cursor, &a));
			assert(a.source_offset == 16 && a.destination.byte_offset == 16 && a.destination.byte_size == 96);
		} else
			assert(a.destination.byte_size == 108);
		assert(cursor == 4 && !vrx_next_upload(&ring, VRX_COMPILE_OPTIMIZED, &cursor, &a));
		cursor = 0;
		for (unsigned j = 0; j < 4; j++) {
			assert(vrx_next_upload(&ring, VRX_COMPILE_REFERENCE, &cursor, &a));
			assert(cursor == j + 1 && a.destination.byte_size == vrx_transfer_bytes(requests[j].bytes));
		}
	}
	/* Two independent claims do not certify their combined useful
	 * length as a contiguous suffix. Check both address spaces against
	 * the unmerged byte reference, including the intervening sentinel. */
	for (unsigned gap = 0; gap < 4; ++gap) {
		_Alignas(16) uint8_t src[64], ref[64], opt[64];
		for (unsigned i = 0; i < 64; i++)
			src[i] = i;
		memset(ref, 0xab, sizeof ref);
		memset(opt, 0xab, sizeof opt);
		vrx_upload_request_t requests[2];
		ring.mapped_base = src;
		plan             = (vrx_upload_plan_t){.buffers = {{0}, {0}, {5}}, .requests = requests, .state = VRX_SEALED, .capacity = {0, 0, 64}, .limits = {.storage_bytes = 64, .staging_bytes = 64, .max_uploads = 2}};
		for (unsigned i = 0; i < 2; ++i) {
			/* Simulate independently advanced heads between claims. */
			if (i) {
				plan.used.staging += gap & 1 ? 4 : 0;
				plan.used.destination[VRX_FRAME_STORAGE] += gap & 2 ? 4 : 0;
			}
			vrx_reservation_t base;
			assert(vrx_reserve_instances(&ring, 1, 16, &base) && base.request == i);
			requests[i] = (vrx_upload_request_t){VRX_FRAME_STORAGE, base.source, base.destination, 16};
		}
		assert(vrx_uploads_freeze(&plan, true));
		assert(plan.table_count == 1 && plan.table_bytes == 16);
		for (int mode = VRX_COMPILE_OPTIMIZED; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			cursor     = 0;
			uint32_t n = 0, matched = 0;
			while (vrx_next_upload(&ring, mode, &cursor, &a)) {
				assert(vrx_uploads_match(&ring, &matched, a.source_generation, a.source_offset, a.destination) && matched == cursor);
				memcpy((mode == VRX_COMPILE_REFERENCE ? ref : opt) + a.destination.byte_offset, src + a.source_offset, a.destination.byte_size);
				++n;
			}
			assert(matched == 2 && n == ((gap || mode == VRX_COMPILE_REFERENCE) ? 2u : 1u));
		}
		assert(!memcmp(ref, opt, sizeof ref));
	}
	return 0;
}
