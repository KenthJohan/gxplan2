#include "test_gpu.h"
#include "../src/rendering/resources/upload.h"
#include "../src/rendering/backend/internal.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static vrx_gcmd_array_t array_draw(vrx_backend_t *backend)
{
	return (vrx_gcmd_array_t){
	.geometry       = {.vertices = {test_buffer(backend, VRX_BUFFER_VERTEX, 64), 0, 64}, .vertex_stride = 4, .count = 3},
	.instance_count = 1,
	};
}

static vrx_gcmd_indexed_t indexed_draw(vrx_backend_t *backend, vrx_gring_slice_t matrices)
{
	return (vrx_gcmd_indexed_t){
	.geometry = {
	.vertices      = {test_buffer(backend, VRX_BUFFER_VERTEX, 64), 0, 64},
	.indices       = {test_buffer(backend, VRX_BUFFER_INDEX, 64), 0, 64},
	.vertex_stride = 4,
	.index_format  = VRX_INDEX_U16,
	.count         = 3,
	},
	.instance_owner = matrices.instance_owner,
	.instances      = matrices.destination,
	.instance_count = 1,
	};
}

enum { WORKERS = 4,
	ALLOCS     = 128 };

typedef struct {
	vrx_gring_allocator_t *ring;
	uint32_t               offsets[ALLOCS];
	unsigned char          value;
} worker_t;

static void *allocate_worker(void *arg)
{
	worker_t *worker = arg;
	for (int i = 0; i < ALLOCS; ++i) {
		vrx_gring_slice_t slice;
		assert(vrx_gring_alloc(worker->ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 16, 16}}, &slice));
		worker->offsets[i] = slice.destination.byte_offset;
		memset(slice.cpu_ptr, worker->value, 16);
	}
	return NULL;
}

static void test_ring_threads(void)
{
	vrx_gring_allocator_t ring;
	unsigned char        *mapped = aligned_alloc(256, WORKERS * ALLOCS * 16);
	vrx_frame_limits_t    limits = test_limits(WORKERS * ALLOCS * 16);
	assert(mapped && vrx_gring_allocator_init(&ring, &limits));
	assert(vrx_gring_begin(&ring, 0, mapped));
	pthread_t threads[WORKERS];
	worker_t  workers[WORKERS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		workers[i].ring  = &ring;
		workers[i].value = (unsigned char)(i + 1);
		assert(pthread_create(&threads[i], NULL, allocate_worker, &workers[i]) == 0);
	}
	for (int i = 0; i < WORKERS; ++i)
		assert(pthread_join(threads[i], NULL) == 0);
	uint32_t requests;
	uint64_t useful;
	vrx_gring_get_usage(&ring, &requests, &useful);
	assert(requests == WORKERS * ALLOCS);
	assert(useful == WORKERS * ALLOCS * 16);
	bool used[WORKERS * ALLOCS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		for (int j = 0; j < ALLOCS; ++j) {
			uint32_t offset = workers[i].offsets[j];
			assert(offset % 16 == 0 && offset / 16 < WORKERS * ALLOCS && !used[offset / 16]);
			used[offset / 16] = true;
			for (int k = 0; k < 16; ++k)
				assert(mapped[offset + k] == workers[i].value);
		}
	}
	vrx_gring_allocator_fini(&ring);
	free(mapped);
}

_Static_assert(_Generic(((vrx_t2cmd_list_t *)0)->buffer, const uint8_t *: 1, default: 0), "T2 must be read-only to consumers");

static void test_recording(void)
{
	vrx_frame_t      frame;
	vrx_backend_t    backend;
	vrx_t2cmd_list_t list = {0};
	test_backend_init(&backend, 256);
	assert(!vrx_frame_init(&frame, &(vrx_encoder_desc_t){0, 1, 1}));
	assert(!vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, UINT32_MAX, 128}));
	assert(!vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 1, SIZE_MAX}));
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 2, 2 * sizeof(vrx_gcmd_indexed_t)}));
	vrx_gcmd_array_t draw = array_draw(&backend);
	vrx_draw_t       meta = {.pipeline = UINT16_MAX, .material = UINT16_MAX, .sequence = UINT32_MAX};
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(!vrx_encoder_array(vrx_frame_encoder(&frame, 0), meta, &draw));
	test_begin(&backend, &frame);
	vrx_encoder_t worker = vrx_frame_encoder(&frame, 0);
	assert(!vrx_encoder_array(vrx_frame_encoder(&frame, 2), meta, &draw));
	assert(!vrx_encoder_array(worker, meta, NULL));
	assert(!vrx_encoder_indexed(worker, meta, NULL));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.pass = 256}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.pass = 1}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.phase = 1}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.pipeline = 65536}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.material = 65536}, &draw));
	assert(!vrx_encoder_array(worker, (vrx_draw_t){.flags = 4}, &draw));
	assert(vrx_encoder_array(worker, meta, &draw));
	assert(!vrx_encoder_array(worker, meta, &draw)); /* payload limit */
	vrx_gring_slice_t matrices;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrices));
	vrx_gcmd_indexed_t indexed = indexed_draw(&backend, matrices);
	vrx_encoder_t      other   = vrx_frame_encoder(&frame, 1);
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_encoder_indexed(other, (vrx_draw_t){.sequence = i}, &indexed));
	assert(!vrx_encoder_indexed(other, meta, &indexed));
	draw.geometry.count    = 0;
	indexed.instance_count = 0;
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(list.stats.input_draws == 3);
	assert(list.stats.t1_bytes == 3 * 16 + sizeof(draw) + 2 * 64);
	assert(!vrx_encoder_array(worker, meta, &draw));
	assert(!vrx_frame_begin(&frame, backend.resources, &backend.ring, &test_desc));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped); /* compact but unbound */
	assert(vrx_backend_cancel(&backend));
	test_begin(&backend, &frame);
	draw.geometry.count = 3;
	assert(!vrx_encoder_array(worker, meta, &draw)); /* stale encoder */
	worker = vrx_frame_encoder(&frame, 0);
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(!list.stats.input_draws && !list.stats.t1_bytes);
	assert(!vrx_encoder_array(worker, meta, &draw)); /* unused capacity after sealing */
	assert(vrx_backend_cancel(&backend));
	test_begin(&backend, &frame);
	worker = vrx_frame_encoder(&frame, 0);
	assert(vrx_encoder_array(worker, meta, &draw));
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 1), meta, &draw));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE, NULL) && !list.head);
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL) && !list.stats.input_draws);
	assert(!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrices));
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void test_ring(void)
{
	vrx_gring_allocator_t ring;
	vrx_gring_slice_t     a, b;
	void                 *mapped = aligned_alloc(256, 512);
	assert(mapped);
	vrx_frame_limits_t limits = test_limits(512);
	limits.index_bytes        = 255;
	assert(!vrx_gring_allocator_init(&ring, &limits));
	limits.index_bytes   = 256;
	limits.storage_bytes = UINT32_MAX & ~255u;
	assert(!vrx_gring_allocator_init(&ring, &limits));
	limits.storage_bytes = 768;
	assert(vrx_gring_allocator_init(&ring, &limits));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 1}}, &a));
	assert(!vrx_gring_begin(&ring, VRX_FRAMES_IN_FLIGHT, mapped));
	assert(vrx_gring_begin(&ring, 2, (char *)mapped + 4));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 4, 8}}, &a));
	assert(vrx_gring_begin(&ring, 2, mapped));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 0, 4}}, &a));
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 3, 4}}, &a));
	assert(a.destination.byte_offset == 1024 && a.cpu_ptr == mapped);
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 16}}, &b));
	assert(b.destination.byte_offset == 512 && b.cpu_ptr == (char *)mapped + 16);
	assert(a.destination.buffer.id != b.destination.buffer.id);
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 64, 64}}, &a));
	assert(a.destination.byte_offset == 1536 && a.cpu_ptr == (char *)mapped + 64);
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 0}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 3}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 512}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){(vrx_allocation_kind_t)99, 1, {0, 1, 4}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){(vrx_allocation_kind_t)-1, 1, {0, 1, 4}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, UINT32_MAX, 16}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 249, 4}}, &a));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 385, 4}}, &a));
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 248, 4}}, &a));
	assert(a.destination.byte_offset == 520 && a.cpu_ptr == (char *)mapped + 128);
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 136, 4}}, &a));
	assert(a.destination.byte_offset == 1028 && a.cpu_ptr == (char *)mapped + 376);
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 1, 1}}, &a));
	vrx_gring_allocator_fini(&ring);
	free(mapped);
}

typedef struct {
	vrx_gring_allocator_t *ring;
	uint32_t               indices[ALLOCS];
} transform_worker_t;

static void *allocate_transform_worker(void *arg)
{
	transform_worker_t *worker = arg;
	for (int i = 0; i < ALLOCS; ++i) {
		vrx_gring_slice_t slice;
		assert(vrx_gring_alloc(worker->ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &slice));
		worker->indices[i] = slice.instance_owner - 1;
		assert(slice.destination.byte_offset == worker->indices[i] * 64);
		memset(slice.cpu_ptr, i, sizeof(float[16]));
	}
	return NULL;
}

static void test_instance_ownership(void)
{
	enum { CAPACITY = WORKERS * ALLOCS * sizeof(float[16]) };
	void                 *mapped = aligned_alloc(256, CAPACITY);
	vrx_gring_allocator_t ring;
	vrx_owner_cache_t     range  = {0};
	vrx_frame_limits_t    limits = test_limits(CAPACITY);
	assert(mapped && vrx_gring_allocator_init(&ring, &limits));
	const vrx_layout_t layout = {1, 64, 64};
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, NULL));
	assert(vrx_gring_begin(&ring, 2, mapped));
	vrx_gring_slice_t geometry, generic, matrices;
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 1}}, &geometry));
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 64, 64}}, &generic));
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &matrices));
	uint32_t base = matrices.destination.byte_offset / sizeof(float[16]);
	assert(!vrx_instance_range(ring.uploads, layout, matrices.instance_owner, generic.destination.byte_offset, &range));
	assert(vrx_instance_range(ring.uploads, layout, matrices.instance_owner, base * 64, &range));
	assert(range.start == base * 64 && range.end == (base + 2) * 64);
	assert(vrx_instance_range(ring.uploads, layout, matrices.instance_owner, (base + 1) * 64, &range));
	assert(!vrx_instance_range(ring.uploads, layout, matrices.instance_owner, (base + 2) * 64, &range));
	assert(!vrx_instance_range(ring.uploads, layout, matrices.instance_owner, UINT32_MAX, &range));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 0, {1, 64, 64}}, &matrices));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, UINT32_MAX, {1, 64, 64}}, &matrices));
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, NULL));
	assert(vrx_gring_begin(&ring, 0, mapped));
	range = (vrx_owner_cache_t){0};
	assert(!vrx_instance_range(ring.uploads, layout, matrices.instance_owner, base * 64, &range));
	pthread_t          threads[WORKERS];
	transform_worker_t workers[WORKERS] = {0};
	for (int i = 0; i < WORKERS; ++i) {
		workers[i].ring = &ring;
		assert(pthread_create(&threads[i], NULL, allocate_transform_worker, &workers[i]) == 0);
	}
	for (int i = 0; i < WORKERS; ++i)
		assert(pthread_join(threads[i], NULL) == 0);
	uint32_t requests;
	uint64_t useful;
	vrx_gring_get_usage(&ring, &requests, &useful);
	assert(requests == WORKERS * ALLOCS);
	assert(useful == WORKERS * ALLOCS * sizeof(float[16]));
	bool used[WORKERS * ALLOCS] = {0};
	for (int i = 0; i < WORKERS; ++i)
		for (int j = 0; j < ALLOCS; ++j) {
			uint32_t index = workers[i].indices[j];
			assert(index < WORKERS * ALLOCS && !used[index]);
			used[index] = true;
			assert(vrx_instance_range(ring.uploads, layout, index + 1, index * 64, &range));
			assert(range.start == index * 64 && range.end == (index + 1) * 64);
		}
	assert(ring.uploads->used.owners == WORKERS * ALLOCS);
	assert(!vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &matrices));

	vrx_gring_allocator_fini(&ring);
	free(mapped);
}

static void test_array_transactions(void)
{
	alignas(256) uint8_t bytes[256];
	memset(bytes, 0x7e, sizeof(bytes));
	vrx_gring_allocator_t ring;
	assert(vrx_gring_allocator_init(&ring, &(vrx_frame_limits_t){256, 256, 256, 256, 3}));
	assert(vrx_gring_begin(&ring, 0, bytes));
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 3, {0, 5, 4}}, &slice));
	assert(slice.destination.byte_size == 15 && slice.request == 0 && !bytes[15]);
	memset(slice.cpu_ptr, 1, 15);
	vrx_upload_plan_t   *plan   = ring.uploads;
	vrx_frame_usage_t    before = plan->used;
	vrx_upload_request_t requests[3];
	memcpy(requests, plan->requests, sizeof(requests));
	const vrx_allocation_t invalid[] = {
	{VRX_ALLOC_INSTANCE, 1, {0, 64, 64}},
	{VRX_ALLOC_STORAGE, 1, {2, 64, 64}},
	{VRX_ALLOC_INSTANCE, 1, {2, 48, 32}},
	{VRX_ALLOC_INDEX, UINT32_MAX / 4 + 2, {0, 4, 4}},
	{VRX_ALLOC_INSTANCE, 4, {2, 64, 64}}};
	vrx_gring_block_t block;
	for (unsigned i = 0; i < SDL_arraysize(invalid); ++i) {
		assert(!vrx_gring_alloc(&ring, invalid + i, &slice));
		assert(!vrx_gring_alloc_block(&ring, 2, invalid + i, &block));
	}
	const vrx_allocation_t array = {VRX_ALLOC_INSTANCE, 1, {2, 64, 64}};
	assert(!vrx_gring_alloc_block(&ring, UINT32_MAX, &array, &block));
	assert(!vrx_gring_alloc_block(&ring, 3, &array, &block));
	assert(!memcmp(&before, &plan->used, sizeof(before)) && !memcmp(requests, plan->requests, sizeof(requests)));
	assert(vrx_gring_alloc_block(&ring, 2, &array, &block));
	assert(block.first.request == 1 && block.stride == 64 && block.first.cpu_ptr == bytes + 64);
	assert(plan->used.owners == 2 && plan->used.useful == 143 && plan->used.count == 3);
	assert(!vrx_gring_alloc(&ring, &array, &slice));
	for (unsigned i = 16; i < 64; ++i)
		assert(bytes[i] == 0x7e);
	for (unsigned i = 1; i <= 2; ++i) {
		vrx_owner_cache_t range = {0};
		assert(vrx_instance_range(plan, array.layout, block.first.instance_owner + i - 1, 64 * i, &range));
		assert(range.start == 64 * i && range.end == 64 * (i + 1));
	}
	vrx_gring_allocator_fini(&ring);
}

/* A record aligned to 16 is not necessarily on a 48-byte boundary.
 * Exercise cold and warm owner proofs and invalidate them on rebind. */
static void test_relative_records(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_sdlgpu_pipeline_t pipelines[] = {
	{(SDL_GPUGraphicsPipeline *)&gpu, {17, 48, 16}},
	{(SDL_GPUGraphicsPipeline *)&gpu, {17, 48, 16}}};
	vrx_sdlgpu_views(&b)->pipelines      = pipelines;
	vrx_sdlgpu_views(&b)->pipeline_count = 2;
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 512}));
	vrx_t2cmd_list_t   list  = {0};
	vrx_gcmd_indexed_t cmd   = indexed_draw(&b, (vrx_gring_slice_t){0});
	cmd.flags                = VRX_GCMD_INDEXED_BATCHABLE;
	const uint32_t offsets[] = {256, 304, 256, 304};
	for (unsigned bad = 0; bad <= 4; ++bad) {
		test_begin(&b, &frame);
		vrx_gring_slice_t pad, data;
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 256, 4}}, &pad));
		assert(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, pipelines[0].instances}, &data));
		memset(pad.cpu_ptr, 0, 256);
		memset(data.cpu_ptr, 0, 96);
		assert(data.destination.byte_offset == 256);
		cmd.instance_owner      = data.instance_owner;
		cmd.instances           = data.destination;
		cmd.instances.byte_size = 48;
		for (unsigned i = 0; i < 4; i++) {
			cmd.instances.byte_offset = i == bad ? 272 : offsets[i];
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pipeline = i / 2, .sequence = i}, &cmd));
		}
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode, NULL) == (bad == 4));
			if (bad != 4)
				continue;
			vrx_version_t table;
			assert(vrx_upload_version(&list, 2, 1, &table));
			vrx_instance_record_t *rows = (void *)vrx_record_address(&b.ring, table.write.source);
			for (unsigned i = 0; i < 4; i++) {
				assert(rows[i].byte_offset == offsets[i]);
				rows[i].byte_offset = 272;
				assert(!vrx_backend_submit(&b, &list) && gpu.mapped);
				assert(strstr(SDL_GetError(), "instance ownership or layout"));
				rows[i].byte_offset = offsets[i];
			}
			vrx_validated_frame_t checked;
			assert(!vrx_validate_commands(&b, &list, &checked));
		}
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&b));
}

/* Equal byte spans can have unrelated layouts. Exercise unobservable work
 * too, so checking only live groups or only submission cannot pass. */
static void test_layout_identity(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 256}));
	vrx_t2cmd_list_t      list        = {0};
	vrx_sdlgpu_pipeline_t pipelines[] = {
	{(SDL_GPUGraphicsPipeline *)&gpu, {1, 64, 64}},
	{(SDL_GPUGraphicsPipeline *)&gpu, {2, 64, 64}},
	{(SDL_GPUGraphicsPipeline *)&gpu, {0}},
	{(SDL_GPUGraphicsPipeline *)&gpu, {1, 64, 3}}};
	vrx_sdlgpu_views(&b)->pipelines      = pipelines;
	vrx_sdlgpu_views(&b)->pipeline_count = SDL_arraysize(pipelines);
	vrx_gcmd_indexed_t cmd               = indexed_draw(&b, (vrx_gring_slice_t){0});
	cmd.flags                            = VRX_GCMD_INDEXED_LOGICAL_IDS;
	vrx_texture_view_t     color         = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	const vrx_allocation_t arrays[]      = {
    {VRX_ALLOC_INSTANCE, 1, {1, 64, 64}},
    {VRX_ALLOC_INSTANCE, 1, {2, 64, 64}},
    {VRX_ALLOC_INSTANCE, 1, {1, 64, 16}},
    {VRX_ALLOC_INSTANCE, 2, {1, 32, 32}},
    {VRX_ALLOC_STORAGE, 1, {0, 64, 64}}};
	for (unsigned i = 0; i < SDL_arraysize(arrays); ++i) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.ring, color));
		vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
		assert(vrx_graph_mesh(e, (vrx_mesh_t){1, 2}, &cmd.geometry));
		void *data = vrx_graph_alloc(e, 3, &arrays[i]);
		assert(data);
		memset(data, 0, 64);
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = 1, .mesh = {1, 2}, .instances = 3, .flags = cmd.flags, .color.output = 4}));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode, NULL) == (i == 0));
			assert(!list.head);
			if (i)
				assert(strstr(vrx_logical_error(), "pipeline layout") && strstr(vrx_logical_error(), "version 3"));
		}
		assert(vrx_backend_cancel(&b));
	}
	for (unsigned p = 1; p < SDL_arraysize(pipelines); ++p) {
		test_begin(&b, &frame);
		vrx_gring_slice_t s;
		assert(vrx_gring_alloc(&b.ring, arrays, &s));
		memset(s.cpu_ptr, 0, 64);
		cmd.instances      = s.destination;
		cmd.instance_owner = s.instance_owner;
		vrx_encoder_t e    = vrx_frame_encoder(&frame, 0);
		assert(vrx_encoder_indexed(e, (vrx_draw_t){0}, &cmd));
		assert(vrx_encoder_indexed(e, (vrx_draw_t){.pipeline = p, .sequence = 1}, &cmd));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode)
			assert(!vrx_frame_compile(&frame, &list, mode, NULL));
		assert(vrx_backend_cancel(&b));
	}
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		test_begin(&b, &frame);
		vrx_gring_slice_t s[SDL_arraysize(arrays)];
		for (unsigned i = 0; i < SDL_arraysize(arrays); ++i) {
			assert(vrx_gring_alloc(&b.ring, arrays + i, s + i));
			memset(s[i].cpu_ptr, 0, 64);
		}
		for (unsigned i = 0; i < 2; ++i) {
			cmd.instances      = s[i].destination;
			cmd.instance_owner = s[i].instance_owner;
			assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pipeline = i, .sequence = i}, &cmd));
		}
		assert(vrx_frame_compile(&frame, &list, mode, NULL));
		if (mode == VRX_COMPILE_OPTIMIZED)
			assert(list.stats.emitted_copies == 1);
		vrx_version_t table;
		assert(vrx_upload_version(&list, SDL_arraysize(arrays), 5, &table));
		vrx_instance_record_t *record   = (void *)(b.ring.mapped_base + table.write.source);
		uint32_t               original = record->byte_offset;
		for (unsigned i = 1; i < SDL_arraysize(arrays); ++i) {
			record->byte_offset = s[i].destination.byte_offset;
			assert(!vrx_backend_submit(&b, &list) && gpu.mapped);
			assert(strstr(SDL_GetError(), "instance ownership or layout"));
		}
		record->byte_offset = original;
		assert(vrx_backend_cancel(&b));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&b));
}

static void begin_gapped(vrx_backend_t *backend, vrx_frame_t *frame, vrx_gring_slice_t *a, vrx_gring_slice_t *gap, vrx_gring_slice_t *b)
{
	test_begin(backend, frame);
	assert(vrx_gring_alloc(&backend->ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, a));
	assert(vrx_gring_alloc(&backend->ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 64, 64}}, gap));
	assert(vrx_gring_alloc(&backend->ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, b));
}

static void test_indexed_batch_compile(void)
{
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 4, 1024}));
	vrx_backend_t backend;
	test_backend_init(&backend, 256);
	vrx_gring_slice_t transform_a, gap, transform_b;
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);

	vrx_gcmd_indexed_t draw = indexed_draw(&backend, transform_a);
	draw.flags              = VRX_GCMD_INDEXED_BATCHABLE;
	draw.geometry.count     = 6;
	vrx_t2cmd_list_t list   = {0};

	draw.instances      = gap.destination;
	draw.instance_owner = gap.instance_owner;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(vrx_backend_cancel(&backend));
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	draw.instances           = transform_a.destination;
	draw.instance_owner      = transform_a.instance_owner;
	draw.instance_count      = 3;
	draw.instances.byte_size = 3 * sizeof(float[16]);
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(vrx_backend_cancel(&backend));
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	draw.instance_count    = 1;
	draw.instances         = transform_a.destination;
	draw.instance_owner    = transform_a.instance_owner;
	unsigned char *staging = backend.ring.mapped_base;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 1}, &draw));
	draw.instances      = transform_b.destination;
	draw.instance_owner = transform_b.instance_owner;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 2}, &draw));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	unsigned draw_count = 0, storage_bind_count = 0;
	uint32_t instance_count = 0, index_list_base = UINT32_MAX;
	for (size_t cursor = 0; cursor < list.head;) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list.buffer + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op.op);
		assert(size && size <= list.head - cursor);
		if (op.op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			++draw_count;
			instance_count = cmd.instance_count;
		} else if (op.op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			index_list_base = cmd.index;
		} else if (op.op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER || op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, list.buffer + cursor, sizeof(cmd));
			assert(cmd.buffer.id == transform_a.destination.buffer.id);
			assert(cmd.slot == (op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER));
			++storage_bind_count;
		}
		cursor += size;
	}
	assert(draw_count == 1 && instance_count == 2 && index_list_base == 12 && storage_bind_count == 2);
	const vrx_instance_record_t *indices =
	(const vrx_instance_record_t *)(staging + index_list_base * sizeof(vrx_instance_record_t));
	assert(indices[0].byte_offset == transform_a.destination.byte_offset);
	assert(indices[1].byte_offset == transform_b.destination.byte_offset);

	assert(vrx_backend_cancel(&backend));
	begin_gapped(&backend, &frame, &transform_a, &gap, &transform_b);
	draw.instances      = transform_a.destination;
	draw.instance_owner = transform_a.instance_owner;
	draw.flags          = 0;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 1}, &draw));
	draw.instances      = transform_b.destination;
	draw.instance_owner = transform_b.instance_owner;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.pass = 0, .sequence = 2}, &draw));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	draw_count = 0;
	for (size_t cursor = 0; cursor < list.head;) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list.buffer + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op.op);
		assert(size && size <= list.head - cursor);
		draw_count += op.op == VRX_T2OP_DRAW_INDEXED;
		cursor += size;
	}
	assert(draw_count == 2);

	/* Full binding ranges, strides and index formats affect compatibility. */
	assert(vrx_backend_cancel(&backend));
	test_begin(&backend, &frame);
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &transform_a));
	draw.instances      = transform_a.destination;
	draw.instance_owner = transform_a.instance_owner;
	draw.flags          = VRX_GCMD_INDEXED_BATCHABLE;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	draw.geometry.vertices.byte_size = 32;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &draw));
	draw.geometry.vertex_stride = 8;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 2}, &draw));
	draw.geometry.index_format = VRX_INDEX_U32;
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 3}, &draw));
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		assert(vrx_frame_compile(&frame, &list, mode, NULL));
		assert(list.stats.emitted_draws == 4 && !list.stats.batches && list.stats.buffer_changes == 7);
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

/* The first and last matrices come from adjacent allocations. A matching
 * geometry in another arena cannot certify the second packet's range. */
static void test_dense_ranges(void)
{
	vrx_frame_t      frame;
	vrx_backend_t    backend;
	vrx_t2cmd_list_t list = {0};
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){2, 1, 128}));
	test_backend_init(&backend, 512);
	vrx_gcmd_indexed_t draw = indexed_draw(&backend, (vrx_gring_slice_t){0});
	const struct {
		uint32_t offset, bytes, count;
		bool     valid;
	} cases[] = {
	{0, 128, 2, false}, {64, 64, 1, true}, {0, 192, 1, false}, {128, 64, 1, false},
	{64, 64, 2, false}, {64, 0, 1, false}, {1, 64, 1, false}, {0, 65, 1, false},
	{UINT32_MAX - 63, 128, 1, false}, {64, UINT32_MAX - 63, 1, false}};
	for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
		test_begin(&backend, &frame);
		vrx_gring_slice_t first, second;
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &first));
		assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, {1, 64, 64}}, &second));
		memset(first.cpu_ptr, 0, 64);
		memset(second.cpu_ptr, 0, 64);
		draw.instances      = first.destination;
		draw.instance_owner = first.instance_owner;
		draw.instance_count = 1;
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &draw));
		draw.instance_owner        = cases[i].offset == 64 ? second.instance_owner : first.instance_owner;
		draw.instances.byte_offset = cases[i].offset;
		draw.instances.byte_size   = cases[i].bytes;
		draw.instance_count        = cases[i].count;
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 1), (vrx_draw_t){0}, &draw));
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
			assert(vrx_frame_compile(&frame, &list, mode, NULL) == cases[i].valid);
			if (cases[i].valid)
				assert(list.stats.instances == 1 + cases[i].count);
			else
				assert(!list.head && !list.stats.input_draws && gpu.mapped);
		}
		assert(vrx_backend_cancel(&backend));
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void begin_validation(vrx_backend_t *backend, vrx_frame_t *frame, vrx_gcmd_indexed_t *valid,
vrx_gring_slice_t *transform, vrx_gring_slice_t *gap)
{
	vrx_gring_slice_t later;
	begin_gapped(backend, frame, transform, gap, &later);
	valid->instances      = transform->destination;
	valid->instance_owner = transform->instance_owner;
}

static void test_validation(void)
{
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 8, 1024}));
	vrx_t2cmd_list_t list = {0};

	vrx_backend_t backend;
	test_backend_init(&backend, 512);
	vrx_gring_slice_t  transform = {0}, gap;
	vrx_gcmd_indexed_t valid     = indexed_draw(&backend, transform);
	vrx_gcmd_indexed_t draw;
/* A valid neighbor in recording order must never certify a different
 * slice or hide a bad per-draw field. Execution reverses this pair. */
#define REJECT(field, value)                                                                            \
	do {                                                                                                \
		begin_validation(&backend, &frame, &valid, &transform, &gap);                                   \
		draw       = valid;                                                                             \
		draw.field = (value);                                                                           \
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 1}, &valid)); \
		assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &draw));              \
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode)                                       \
			assert(!vrx_frame_compile(&frame, &list, mode, NULL) && !list.head);                        \
		assert(vrx_backend_cancel(&backend));                                                           \
	} while (0)
	REJECT(geometry.index_format, 3);
	REJECT(geometry.index_format, VRX_INDEX_NONE);
	REJECT(geometry.indices.byte_size, 5);
	REJECT(geometry.indices.byte_size, UINT32_MAX);
	REJECT(geometry.indices.byte_offset, UINT32_MAX - 1);
	REJECT(geometry.indices.byte_offset, 1);
	REJECT(geometry.indices.buffer, valid.geometry.vertices.buffer);
	REJECT(geometry.vertices.buffer, valid.geometry.indices.buffer);
	REJECT(geometry.vertices.byte_offset, UINT32_MAX - 3);
	REJECT(geometry.vertices.byte_size, 3);
	REJECT(geometry.vertices.byte_offset, 2);
	REJECT(geometry.vertices.byte_size, 0);
	REJECT(geometry.vertex_stride, 0);
	REJECT(geometry.vertex_stride, 3);
	REJECT(geometry.count, UINT32_MAX);
	REJECT(geometry.count, 0);
	REJECT(instance_count, UINT32_MAX);
	REJECT(instance_count, 0);
	REJECT(instance_owner, 0);
	REJECT(instance_owner, 2);
	REJECT(instance_owner, 3);
	REJECT(instances.byte_offset, 1);
	REJECT(instances.byte_size, sizeof(float[16]) - 1);
	REJECT(instances.byte_size, UINT32_MAX);
	REJECT(instances, gap.destination);
	REJECT(instances.byte_size, 3 * sizeof(float[16]));
	REJECT(instances.byte_offset, UINT32_MAX - 63);
	REJECT(instances.byte_size, UINT32_MAX - 63);
	REJECT(geometry.indices.byte_size, 4);
	REJECT(geometry.vertices.byte_size, 65);
	REJECT(geometry.vertices.byte_offset, 4);
	REJECT(geometry.vertices, transform.destination);
#undef REJECT
	begin_validation(&backend, &frame, &valid, &transform, &gap);

	draw       = valid;
	draw.flags = 4;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &draw));
	draw                = valid;
	draw.instance_owner = (1u << 30) | valid.instance_owner;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &draw));
	draw                            = valid;
	draw.geometry.indices.buffer.id = UINT64_MAX;
	assert(!vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &draw));
	vrx_gcmd_array_t   array    = array_draw(&backend);
	vrx_buffer_slice_t vertices = array.geometry.vertices;
	assert(vrx_backend_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	vrx_gring_slice_t v;
	assert(vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 16, 4}}, &v));
	array.geometry.vertices             = v.destination;
	array.geometry.vertices.byte_offset = 132; /* Past the used partition, within physical capacity. */
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(vrx_backend_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	array.geometry.vertices = vertices;
	array.geometry.count    = UINT32_MAX;
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(vrx_backend_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	array.geometry.count   = 3;
	array.geometry.indices = valid.geometry.indices;
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);

	/* Replay validates the snapshot independently of T1, before unmapping. */
	assert(vrx_backend_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	array.geometry.indices = (vrx_buffer_slice_t){0};
	assert(vrx_encoder_array(vrx_frame_encoder(&frame, 0), (vrx_draw_t){.sequence = 0}, &array));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	--list.head;
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
	++list.head;
	vrx_t2cmd_op_t invalid = {UINT32_MAX};
	memcpy((uint8_t *)list.buffer, &invalid, sizeof(invalid));
	assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);

	assert(vrx_backend_cancel(&backend));
	begin_validation(&backend, &frame, &valid, &transform, &gap);
	assert(vrx_encoder_indexed(vrx_frame_encoder(&frame, 0), (vrx_draw_t){0}, &valid));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	vrx_instance_record_t *indices = NULL;
	for (size_t cursor = 0; cursor < list.head;) {
		uint8_t       *data = (uint8_t *)list.buffer + cursor;
		vrx_t2cmd_op_t op;
		memcpy(&op, data, sizeof(op));
		size_t width = vrx_t2_op_size(op.op);
		assert(width && width <= list.head - cursor);
		if (op.op == VRX_T2OP_BIND_VERTEX_BUFFER || op.op == VRX_T2OP_BIND_INDEX_BUFFER) {
			vrx_t2cmd_bind_buffer_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_bind_buffer_t bad = saved;
			bad.slice.buffer.id ^= UINT64_C(1) << 32;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			bad                 = saved;
			bad.slice.byte_size = 1;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			bad              = saved;
			bad.element_size = 3;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		} else if (op.op == VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER || op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) {
			vrx_t2cmd_bind_storage_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_bind_storage_t bad = saved;
			bad.buffer                   = v.destination.buffer;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			bad = saved;
			bad.slot ^= 1;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		} else if (op.op == VRX_T2OP_UPLOAD_BUFFER) {
			vrx_t2cmd_upload_buffer_t upload;
			memcpy(&upload, data, sizeof(upload));
			/* Locate the table even when its copy includes the preceding matrices. */
			uint32_t table = 3 * sizeof(float[16]);
			if (upload.destination.buffer.id == transform.destination.buffer.id &&
			    table >= upload.destination.byte_offset && table - upload.destination.byte_offset < upload.destination.byte_size)
				indices = (vrx_instance_record_t *)(backend.ring.mapped_base + upload.source_offset + (table - upload.destination.byte_offset));
		} else if (op.op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t offset;
			memcpy(&offset, data, sizeof(offset));
			assert(offset.index == 12);
			vrx_t2cmd_instance_index_offset_t bad = {op.op, 0};
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &offset, sizeof(offset));
		} else if (op.op == VRX_T2OP_DRAW_INDEXED) {
			vrx_t2cmd_draw_t saved;
			memcpy(&saved, data, sizeof(saved));
			vrx_t2cmd_draw_t bad = saved;
			bad.count            = UINT32_MAX;
			memcpy(data, &bad, sizeof(bad));
			assert(!vrx_backend_submit(&backend, &list) && gpu.mapped);
			memcpy(data, &saved, sizeof(saved));
		}
		cursor += width;
	}
	assert(indices);
	indices[0].byte_offset = 64;
	assert(!vrx_backend_submit(&backend, &list));
	assert(gpu.mapped && strstr(SDL_GetError(), "instance ownership or layout"));
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
}

static void test_quotas(void)
{
	vrx_gring_allocator_t ring;
	vrx_frame_limits_t    limits = {1024, 1024, 512, 1024, 8};
	alignas(256) uint8_t  bytes[1024];
	assert(vrx_gring_allocator_init(&ring, &limits));
	const uint32_t    demand[] = {257, 5, 256};
	vrx_gring_slice_t slice;
	for (unsigned slot = 0; slot < VRX_FRAMES_IN_FLIGHT; ++slot) {
		assert(vrx_gring_begin(&ring, slot, bytes));
		vrx_upload_plan_t *plan = ring.uploads;
		assert(!plan->partitioned && plan->writers[VRX_FRAME_STORAGE] == bytes);
		assert(vrx_partition_uploads(&ring, demand, false) == VRX_QUOTA_REJECTED);
		assert(vrx_partition_uploads(&ring, (uint32_t[]){257, 5, 257}, true) == VRX_QUOTA_REJECTED);
		assert(vrx_partition_uploads(&ring, (uint32_t[]){0, UINT32_MAX, 0}, true) == VRX_QUOTA_REJECTED);
		assert(!plan->partitioned && !plan->used.count);
		assert(vrx_partition_uploads(&ring, demand, true) == VRX_QUOTA_ACCEPTED);
		memset(bytes, 0xab, sizeof(bytes));
		assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 5, 256}}, &slice));
		assert(slice.cpu_ptr == bytes + 512 && slice.destination.byte_offset == slot * 512);
		memset(slice.cpu_ptr, 42, 5);
		assert(vrx_partition_uploads(&ring, demand, false) == VRX_QUOTA_ERROR);
		/* The next word would fit the GPU and mapping but alias the index. */
		vrx_gring_block_t block;
		assert(!vrx_gring_alloc_block(&ring, 3, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 1, 256}}, &block));
		assert(plan->used.count == 1 && !plan->used.destination[VRX_FRAME_VERTEX]);
		assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 257, 4}}, &slice));
		assert(slice.cpu_ptr == bytes && slice.destination.byte_offset == slot * 1024);
		memset(slice.cpu_ptr, 17, 257);
		assert(bytes[257] == 0 && bytes[260] == 0xab && bytes[512] == 42 && bytes[517] == 0);
		assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 240, 16}}, &slice));
		assert(slice.cpu_ptr == bytes + 768 && slice.destination.byte_offset == slot * 1024);
		memset(slice.cpu_ptr, 19, 240);
		plan->state = VRX_RECORDING;
		vrx_uploads_prepare(plan, true);
		vrx_reservation_t suffix;
		assert(!vrx_reserve_instances(&ring, 1, 32, &suffix));
		assert(plan->used.count == 3 && !plan->table_count);
		assert(vrx_reserve_instances(&ring, 1, 16, &suffix));
		assert(suffix.source == 1008 && suffix.destination == slot * 1024 + 240);
		assert(vrx_uploads_occupied(plan) == 260 + 8 + 256);
	}
	assert(vrx_gring_begin(&ring, 0, bytes));
	assert(vrx_gring_alloc(&ring, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 1024, 16}}, &slice));
	assert(slice.cpu_ptr == bytes && !ring.uploads->partitioned);
	vrx_gring_allocator_fini(&ring);
}

int main(void)
{
	test_quotas();
	test_recording();
	test_ring();
	test_ring_threads();
	test_instance_ownership();
	test_array_transactions();
	test_relative_records();
	test_layout_identity();

	test_indexed_batch_compile();
	test_dense_ranges();
	test_validation();
	return 0;
}
