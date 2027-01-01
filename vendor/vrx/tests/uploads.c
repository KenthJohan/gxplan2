#include "test_gpu.h"
#include "../src/rendering/vrx_t2.h"
#include <pthread.h>
#include <string.h>

static void test_ranges(void)
{
	vrx_backend_t    backend;
	vrx_frame_t      frame;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 1024}));
	vrx_gring_slice_t a, b, c;
	/* Reject transfer tails, gaps, slices crossing gaps and overruns. */
	const uint32_t   invalid[][2] = {{0, 6}, {4, 4}, {8, 4}, {0, 20}, {16, 13}};
	vrx_gcmd_array_t draw         = {
	        .geometry       = {.vertex_stride = 4, .count = 1},
	        .instance_count = 1,
    };
	for (unsigned trial = 0; trial <= SDL_arraysize(invalid); ++trial) {
		test_begin(&backend, &frame);

		memset(backend.ring.mapped_base, 0xab, 256);
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 5, 4}}, &a));
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 4, 16}}, &b));
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 8, 4}}, &c));
		assert(b.destination.byte_offset == 16 && c.destination.byte_offset == 20);
		memset(a.cpu_ptr, 1, 5);
		memset(b.cpu_ptr, 2, 4);
		memset(c.cpu_ptr, 3, 8);
		for (unsigned i = 5; i < 16; ++i)
			assert(backend.ring.mapped_base[i] == (i < 8 ? 0 : 0xab));

		if (trial == SDL_arraysize(invalid)) {
			draw.geometry.vertices           = b.destination;
			draw.geometry.vertices.byte_size = 12;
			draw.geometry.count              = 3;
			assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
			assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
			break;
		}
		draw.geometry.vertices             = a.destination;
		draw.geometry.vertices.byte_offset = invalid[trial][0];
		draw.geometry.vertices.byte_size   = invalid[trial][1];
		assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
		assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
		assert(vrx_backend_cancel(&backend));
	}
	assert(list.stats.emitted_copies == 2 && list.stats.requested_copies == 3);
	assert(list.stats.useful_bytes == 17 && list.stats.transferred_bytes == 20 && list.staging_size == 28);
	vrx_t2cmd_upload_buffer_t copies[2];
	memcpy(copies, list.buffer + sizeof(vrx_t2cmd_op_t), sizeof(copies));
	assert(copies[0].source_offset == 0 && copies[0].destination.byte_size == 8);
	assert(copies[1].source_offset == 16 && copies[1].destination.byte_size == 12);
	bool rejected = false;
	for (size_t cursor = 0; cursor < list.head;) {
		uint32_t op;
		memcpy(&op, list.buffer + cursor, sizeof(op));
		if (op == VRX_T2OP_BIND_VERTEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t binding;
			memcpy(&binding, list.buffer + cursor, sizeof(binding));
			binding.slice.byte_offset = 0;
			memcpy((uint8_t *)list.buffer + cursor, &binding, sizeof(binding));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			assert(strstr(SDL_GetError(), "vertex buffer binding"));
			rejected = true;
		}
		cursor += vrx_t2_op_size(op);
	}
	assert(rejected);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void test_compiler_reservations(void)
{
	vrx_backend_t      backend;
	vrx_frame_t        frame;
	vrx_t2cmd_list_t   first = {0}, second = {0};
	vrx_frame_limits_t limits = {512, 256, 256, 256, 2};
	test_backend_init_limits(&backend, &limits);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 1024}));
	test_begin(&backend, &frame);
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &matrices));
	memset(matrices.cpu_ptr, 0, 128);
	vrx_gcmd_indexed_t draw = {
	.geometry = {
	.vertices      = {test_buffer(&backend, VRX_BUFFER_VERTEX, 12), 0, 12},
	.indices       = {test_buffer(&backend, VRX_BUFFER_INDEX, 6), 0, 6},
	.vertex_stride = 4,
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.instance_owner = matrices.instance_owner,
	.instances      = matrices.destination,
	.instance_count = 1,
	.flags          = VRX_GCMD_INDEXED_BATCHABLE,
	};
	draw.instances.byte_size = 64;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	draw.instances.byte_offset += 64;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &draw));

	/* Reference needs three requests. A failure on the second table
	 * must return the first table's capacity for the optimized retry. */
	assert(!vrx_frame_compile(&frame, &first, VRX_COMPILE_REFERENCE, NULL));
	uint32_t count;
	uint64_t bytes;
	vrx_gring_get_usage(&backend.ring, &count, &bytes);
	assert(count == 1 && bytes == 128 && !first.head);
	assert(vrx_frame_compile(&frame, &first, VRX_COMPILE_OPTIMIZED, NULL));
	assert(first.staging_size == 160 && first.stats.requested_copies == 2 && first.stats.emitted_copies == 1);
	vrx_version_t writes[2];
	assert(vrx_upload_version(&first, 0, 7, writes) && writes[0].origin == VRX_HOST_WRITE);
	assert(vrx_upload_version(&first, 1, 3, writes + 1) && writes[1].origin == VRX_GENERATED_WRITE);
	assert(!vrx_upload_version(&first, 2, 5, writes));
	vrx_logical_desc_t desc    = {.versions = writes, .version_count = 2};
	vrx_logical_t     *logical = vrx_logical_build(&desc);
	assert(logical && writes[1].extent.buffer.byte_offset == 128 && writes[1].write.initialized_bytes == 32);
	vrx_logical_free(logical);
	assert(vrx_frame_compile(&frame, &second, VRX_COMPILE_OPTIMIZED, NULL));
	assert(!vrx_upload_version(&first, 1, 3, writes + 1) && !vrx_logical_build(&desc));
	assert(second.staging_size == first.staging_size && second.plan_revision != first.plan_revision);
	assert(!vrx_backend_submit(&backend, &first) && gpu.mapped && strstr(SDL_GetError(), "Stale"));
	assert(vrx_backend_cancel(&backend));
	assert(!vrx_upload_version(&second, 0, 7, writes));
	test_begin(&backend, &frame);
	vrx_gring_slice_t storage;
	assert(!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 257, 4}}, &storage));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 255, 4}}, &storage));
	assert(!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 1, 4}}, &storage));
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 4, 4}}, &storage));
	assert(storage.cpu_ptr == backend.ring.mapped_base + 256);
	assert(!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 4, 4}}, &storage));
	vrx_t2cmd_list_fini(&first);
	vrx_t2cmd_list_fini(&second);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

enum { WORKERS = 4,
	EACH       = 96,
	WORDS      = WORKERS * EACH / 3 };
static const vrx_allocation_kind_t kinds[] = {VRX_ALLOC_VERTEX, VRX_ALLOC_INDEX, VRX_ALLOC_STORAGE};
typedef struct {
	vrx_gring_allocator_t *ring;
	unsigned               id;
	vrx_buffer_slice_t     slices[EACH];
} producer_t;

static void *produce(void *arg)
{
	producer_t *p = arg;
	for (unsigned i = 0; i < EACH; ++i) {
		vrx_gring_slice_t slice;
		assert(vrx_gring_alloc(p->ring, &(vrx_allocation_t){kinds[i % 3], 1, {0, 4, 4}}, &slice));
		p->slices[i]               = slice.destination;
		*(uint32_t *)slice.cpu_ptr = p->id * EACH + i + 1;
	}
	return NULL;
}

static void test_joined_writes(void)
{
	vrx_backend_t      backend;
	vrx_frame_t        frame;
	vrx_t2cmd_list_t   list   = {0};
	vrx_frame_limits_t limits = {12 * WORDS, 4 * WORDS, 4 * WORDS, 4 * WORDS, WORKERS * EACH};
	test_backend_init_limits(&backend, &limits);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 1, 128}));
	test_begin(&backend, &frame);
	producer_t producers[WORKERS];
	pthread_t  workers[WORKERS];
	for (unsigned i = 0; i < WORKERS; ++i) {
		producers[i] = (producer_t){.ring = &backend.ring, .id = i};
		assert(!pthread_create(&workers[i], NULL, produce, &producers[i]));
	}
	for (unsigned i = 0; i < WORKERS; ++i)
		assert(!pthread_join(workers[i], NULL));

	for (int mode = VRX_COMPILE_OPTIMIZED; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &list, mode, NULL));
		assert(list.stats.requested_copies == WORKERS * EACH && list.stats.transferred_bytes == 12 * WORDS);
		assert(list.stats.emitted_copies == (mode == VRX_COMPILE_REFERENCE ? WORKERS * EACH : 3));
		uint32_t replay[3][WORDS] = {0};
		size_t   cursor           = sizeof(vrx_t2cmd_op_t);
		for (unsigned i = 0; i < list.stats.emitted_copies; ++i) {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			cursor += sizeof(cmd);
			vrx_buffer_slice_t dst   = cmd.destination;
			unsigned           arena = 0;
			while (arena < 3 && dst.buffer.id != producers[0].slices[arena].buffer.id)
				++arena;
			if (mode == VRX_COMPILE_OPTIMIZED)
				assert(arena == i && cmd.source_offset == 4 * WORDS * i);
			assert(arena < 3 && dst.byte_offset + dst.byte_size <= sizeof(replay[arena]));
			assert(cmd.op == VRX_T2OP_UPLOAD_BUFFER && cmd.source_offset + dst.byte_size <= list.staging_size);
			memcpy((uint8_t *)replay[arena] + dst.byte_offset, backend.ring.mapped_base + cmd.source_offset, dst.byte_size);
		}
		for (unsigned w = 0; w < WORKERS; ++w)
			for (unsigned i = 0; i < EACH; ++i)
				assert(replay[i % 3][producers[w].slices[i].byte_offset / 4] == w * EACH + i + 1);
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void test_blocks(void)
{
	vrx_backend_t      backend;
	vrx_frame_t        frame;
	vrx_t2cmd_list_t   list   = {0};
	vrx_frame_limits_t limits = {768, 256, 256, 256, 6};
	test_backend_init_limits(&backend, &limits);
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 1, 128}));
	test_begin(&backend, &frame);
	vrx_gring_allocator_t *r    = &backend.ring;
	uint8_t               *base = r->mapped_base;
	memset(base, 0xcd, 768);
	vrx_gring_block_t block;
	assert(!vrx_gring_alloc_block(r, 0, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 8}}, &block));
	assert(!vrx_gring_alloc_block(r, 2, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 3}}, &block));
	assert(!vrx_gring_alloc_block(r, UINT32_MAX, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 8}}, &block));
	assert(!vrx_gring_alloc_block(r, 2, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, UINT32_MAX, 8}}, &block));
	assert(!vrx_gring_alloc_block(r, 2, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 256}}, &block));
	assert(vrx_gring_alloc_block(r, 2, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 5, 16}}, &block));
	assert(block.first.cpu_ptr == base + 512 && block.stride == 16);
	assert(!block.first.destination.byte_offset && block.first.destination.byte_size == 5);
	memset(block.first.cpu_ptr, 1, 5);
	memset((uint8_t *)block.first.cpu_ptr + block.stride, 2, 5);
	for (unsigned i = 0; i < 24; ++i) {
		uint8_t expected = i % 16 < 5 ? i / 16 + 1 : i % 16 < 8 ? 0 :
		                                                          0xcd;
		assert(base[512 + i] == expected);
	}
	/* A request limit failure cannot move either head. */
	assert(!vrx_gring_alloc_block(r, 5, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 4}}, &block));
	assert(vrx_gring_alloc_block(r, 3, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 4}}, &block));
	assert(block.first.cpu_ptr == base && block.stride == 4);
	for (unsigned i = 0; i < 3; ++i)
		base[4 * i] = i + 1;
	vrx_gring_slice_t last;
	assert(vrx_gring_alloc(r, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 232, 4}}, &last));
	assert(last.cpu_ptr == base + 536 && last.destination.byte_offset == 24);
	memset(last.cpu_ptr, 3, 232);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(!vrx_gring_alloc_block(r, 1, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 4, 4}}, &block));
	assert(list.staging_size == 768 && list.stats.emitted_copies == 3 && list.stats.requested_copies == 6);
	assert(list.stats.useful_bytes == 245 && list.stats.transferred_bytes == 260);
	vrx_t2cmd_upload_buffer_t copies[3];
	uint8_t                  *data = (uint8_t *)list.buffer + sizeof(vrx_t2cmd_op_t);
	memcpy(copies, data, sizeof(copies));
	assert(copies[0].source_offset == 0 && copies[0].destination.byte_size == 12);
	assert(copies[1].source_offset == 512 && copies[1].destination.byte_size == 8);
	assert(copies[2].source_offset == 528 && copies[2].destination.byte_size == 240);
	/* Reject a forged copy covering the unowned gap, even in bounds. */
	copies[1].destination.byte_size = 16;
	memcpy(data, copies, sizeof(copies));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE, NULL));
	assert(list.stats.emitted_copies == 6);
	memcpy(copies, list.buffer + sizeof(vrx_t2cmd_op_t), sizeof(copies));
	assert(copies[0].source_offset == 512 && copies[1].source_offset == 528 && copies[2].source_offset == 0);
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

int main(void)
{
	test_blocks();
	test_ranges();
	test_compiler_reservations();
	test_joined_writes();
	return 0;
}
