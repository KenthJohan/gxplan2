#pragma once
/* Inject failures before mapping and during instance generation. */
#include "../../src/rendering/backend/vulkan/internal.h"
#include "../../src/rendering/compiler/plan.h"

static vkx_placement_t placement;
static bool            fail_wait, corrupt_generation;
enum { PARTITION = 512 };

extern __typeof__(vkWaitForFences)      __real_vkWaitForFences;
extern __typeof__(vrx_gather_instances) __real_vrx_gather_instances;

VkResult __wrap_vkWaitForFences(VkDevice device, uint32_t n, const VkFence *fences, VkBool32 all, uint64_t timeout)
{
	if (fail_wait)
		return VK_TIMEOUT;
	return __real_vkWaitForFences(device, n, fences, all, timeout);
}

bool __wrap_vrx_gather_instances(const vrx_workspace_t *w, const vrx_gring_allocator_t *t, const vrx_snapshot_t *snapshot, uint32_t first, uint32_t end)
{
	if (!corrupt_generation)
		return __real_vrx_gather_instances(w, t, snapshot, first, end);
	assert(t->uploads->used.owners == 1);
	t->uploads->owners[0].layout.id++;
	bool ok = __real_vrx_gather_instances(w, t, snapshot, first, end);
	t->uploads->owners[0].layout.id--;
	return ok;
}

static vkx_buffer_t *frame_storage(vrx_renderer_t *r)
{
	return vrx_registry_frame(r->backend.resources, VRX_FRAME_STORAGE);
}

static vrx_renderer_t *placement_renderer(vrx_compile_mode_t mode)
{
	vrx_vulkan_desc_t desc = {.context = images.context, .renderer = {.mode = mode, .limits = {1024, 256, 256, PARTITION, 16}}};
	vkx_t            *s    = vkx_open(&desc, true);
	assert(s);
	s->placement            = placement;
	s->extra_staging_budget = (uint64_t)desc.renderer.limits.staging_bytes * VRX_FRAMES_IN_FLIGHT;
	vrx_renderer_t *r       = vrx_renderer_open(&s->base, &desc.renderer);
	assert(r);
	test_begin(&images);
	vkCmdFillBuffer(images.cmd, frame_storage(r)->handle, 0, VK_WHOLE_SIZE, 0xabababab);
	test_finish(&images);
	return r;
}

static void marker(vrx_renderer_t *r, uint8_t tag)
{
	vrx_gring_slice_t slice;
	assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 3, 4}}, &slice));
	memset(slice.cpu_ptr, tag, 3);
}

/* The same original log describes every placement, including the case
 * where the GPU issues no storage copies. Both views can name a single
 * matrix result. Generated tables belong to the indexed reader only. */
static void check_writes(vrx_renderer_t *r, unsigned frame, vrx_compile_mode_t mode)
{
	uint32_t      tables = 2 + (mode == VRX_COMPILE_REFERENCE && frame % 2);
	uint32_t      slot   = frame % VRX_FRAMES_IN_FLIGHT;
	uint32_t      base   = slot * PARTITION;
	vrx_version_t versions[6];
	vrx_access_t  reads[4] = {{.version = 101, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE}};
	assert(vrx_renderer_stats(r).compile.requested_copies == 5 + tables);
	vrx_upload_stats_t uploads = vrx_renderer_stats(r).compile.uploads;
	assert(uploads.reservations == 5 && uploads.useful_bytes == 262 && uploads.entry_bytes == 264);
	assert(uploads.tables == tables && uploads.table_bytes == 64 && uploads.occupied_bytes == 400);
	for (uint32_t j = 0; j < 3 + tables; ++j) {
		vrx_version_t *v = versions + j;
		assert(vrx_renderer_upload_version(r, 2 + j, 100 + j, v));
		assert(v->write.slot == slot && v->write.generation == versions[0].write.generation &&
		       v->write.revision == versions[0].write.revision && v->write.request == 2 + j);
		assert(v->extent.buffer.buffer.id == versions[0].extent.buffer.buffer.id &&
		       v->write.source == 512 + v->extent.buffer.byte_offset - base);
		if (j < 3) {
			uint32_t offsets[] = {0, 64, 192};
			assert(v->origin == VRX_HOST_WRITE && v->extent.buffer.byte_offset == base + offsets[j]);
			assert(v->extent.buffer.byte_size == (j == 1 ? 128u : 3u));
			assert(v->write.initialized_bytes == (j == 1 ? 128u : 4u));
		} else {
			uint32_t bytes = j == 3 || tables == 2 ? 32 : 16;
			assert(v->origin == VRX_GENERATED_WRITE && v->extent.buffer.byte_size == bytes);
			assert(v->write.initialized_bytes == bytes && v->extent.buffer.byte_offset == base + 208 + (j == 3 ? 0 : j == 4 ? 32 :
			                                                                                                                  48));
			reads[j - 2] = (vrx_access_t){.version = v->id, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE};
		}
	}
	vrx_work_t work[] = {
	{.id = 41, .kind = VRX_WORK_RENDER, .render = &(vrx_render_group_t){0}, .accesses = reads, .access_count = 1 + tables, .observable = true},
	{.id = 55, .kind = VRX_WORK_RENDER, .render = &(vrx_render_group_t){0}, .accesses = reads, .access_count = 1, .observable = true}};
	vrx_logical_phase_t phase   = {19, VRX_PHASE_STRICT, (vrx_work_id_t[]){41, 55}, 2};
	vrx_logical_pass_t  pass    = {1, &phase, 1};
	vrx_logical_desc_t  desc    = {.versions = versions, .version_count = 3 + tables, .work = work, .work_count = 2, .passes = &pass, .pass_count = 1};
	vrx_logical_t      *logical = vrx_logical_build(&desc);
	assert(logical && logical->groups[1].accesses[0].version == logical->groups[0].accesses[0].version);
	assert(logical->groups[0].accesses[1].range.buffer.byte_offset == base + 208);
	vrx_graph_t *graph = vrx_graph_build(logical);
	assert(graph && graph->live_count == 2 && graph->dependency_count == 1);
	assert(graph->schedule[0]->work->id == 41 && graph->schedule[1]->work->id == 55);
	assert(graph->dependencies[0].reasons == VRX_DEP_ORDER);
	vrx_graph_free(graph);
	vrx_logical_free(logical);
	versions[0].extent.buffer.byte_size = 4;
	assert(!vrx_logical_build(&desc));
	versions[0].extent.buffer.byte_size = 3;
	versions[3].write.slot              = (slot + 1) % VRX_FRAMES_IN_FLIGHT;
	assert(!vrx_logical_build(&desc));
}

static void reject_corruption(vrx_renderer_t *r)
{
	vrx_backend_t              *b      = &r->backend;
	vrx_upload_plan_t          *plan   = b->ring.uploads;
	const vrx_upload_request_t *table  = plan->requests + plan->producers.count;
	vrx_instance_record_t      *record = (void *)vrx_record_address(&b->ring, table->source_offset);
	vrx_instance_record_t       saved  = record[1];
	uint32_t                    base   = b->ring.frame_index * b->ring.uploads->limits.storage_bytes;
	/* Unallocated slot, adjacent partitions, overflow and all three
	 * forbidden words of the index-only layout. */
	vrx_instance_record_t invalid[] = {
	{base, 0, 0, 0}, {base - 1, 0, 0, 0}, {base + b->ring.uploads->limits.storage_bytes, 0, 0, 0}, {UINT32_MAX, 0, 0, 0},
	{base + 128, 1, 0, 0}, {base + 128, 0, 1, 0}, {base + 128, 0, 0, 1}};
	for (unsigned i = 0; i < SDL_arraysize(invalid); i++) {
		record[1] = invalid[i];
		assert(!vrx_renderer_submit(r) && b->ring.mapped_base);
	}
	record[1] = saved;
	/* An upload extending into the untouched alignment gap must fail
	 * even if it would not issue a device command. */
	unsigned mutations = 0;
	for (size_t cursor = 0; cursor < r->commands.head;) {
		uint8_t *bytes = (uint8_t *)r->commands.buffer + cursor;
		uint32_t op;
		memcpy(&op, bytes, sizeof op);
		if (op == VRX_T2OP_UPLOAD_BUFFER) {
			vrx_t2cmd_upload_buffer_t upload;
			memcpy(&upload, bytes, sizeof upload);
			if (upload.destination.buffer.id == plan->buffers[VRX_FRAME_STORAGE].id &&
			    (upload.destination.byte_offset == base || upload.source_offset == table->source_offset)) {
				vrx_t2cmd_upload_buffer_t bad = upload;
				if (upload.source_offset == table->source_offset)
					bad.destination.byte_size -= 4;
				else
					bad.destination.byte_size += 4;
				memcpy(bytes, &bad, sizeof bad);
				assert(!vrx_renderer_submit(r) && b->ring.mapped_base);
				memcpy(bytes, &upload, sizeof upload);
				mutations++;
			}
		} else if (op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET) {
			vrx_t2cmd_instance_index_offset_t push;
			memcpy(&push, bytes, sizeof push);
			push.index++;
			memcpy(bytes, &push, sizeof push);
			assert(!vrx_renderer_submit(r) && b->ring.mapped_base);
			push.index--;
			memcpy(bytes, &push, sizeof push);
			mutations++;
		}
		cursor += vrx_t2_op_size(op);
	}
	assert(mutations == 3);
}

static void check_publication(vrx_renderer_t *r, unsigned frame, vrx_compile_mode_t mode)
{
	const vkx_t              *s     = (const vkx_t *)r->backend.state;
	const vkx_upload_stats_t *stats = &s->slots[frame % VRX_FRAMES_IN_FLIGHT].uploads;
	bool                      local = placement.producers == VKX_LOCAL || placement.records == VKX_LOCAL || placement.producers == VKX_COPY_LOCAL;
	assert(s->extra_staging_bytes == (local ? 1024 * VRX_FRAMES_IN_FLIGHT : 0));
	bool     ref       = mode == VRX_COMPILE_REFERENCE;
	unsigned producers = ref ? 3 : 2;
	unsigned tables    = ref ? 2 + frame % 2 : 1;
	unsigned direct    = vkx_direct(placement.producers) ? 136 : 0;
	unsigned regions   = direct ? producers : 0;
	if (vkx_direct(placement.records)) {
		direct += 64;
		regions += tables;
	}
	assert(stats->direct_bytes == direct && stats->direct_regions == regions);
	unsigned host = 0, copies = 0;
	if (placement.producers == VKX_COPY_LOCAL) {
		host   = 328;
		copies = producers + tables + 2;
	} else if (placement.producers == VKX_COPY_DIRECT) {
		host   = 200;
		copies = producers + tables;
	}
	assert(stats->host_bytes == host && stats->host_regions == copies);
}

static void check_partitions(vrx_renderer_t *r)
{
	/* Replay all producer and generated bytes independently, including
	 * both zero tails, the two alignment gaps and the unused suffix. */
	uint8_t expected[VRX_FRAMES_IN_FLIGHT * PARTITION];
	memset(expected, 0xab, sizeof expected);
	for (unsigned slot = 0; slot < VRX_FRAMES_IN_FLIGHT; slot++) {
		unsigned frame = slot + VRX_FRAMES_IN_FLIGHT;
		uint8_t *dst   = expected + slot * PARTITION;
		memset(dst, frame, 3);
		dst[3]           = 0;
		float models[32] = {[0] = 1, [5] = 1, [16] = 2, [21] = 1};
		memcpy(dst + 64, models, sizeof models);
		memset(dst + 192, frame + 16, 3);
		dst[195]                        = 0;
		unsigned              index     = slot * PARTITION + 64;
		vrx_instance_record_t records[] = {{index, 0, 0, 0}, {index + 64, 0, 0, 0},
		{index, frame % 2 ? 42 : 41, 0, 0}, {index + 64, frame % 2 ? 43 : 41, frame % 2 ? 0 : 1, 0}};
		memcpy(dst + 208, records, sizeof records);
	}
	test_begin(&images);
	VkMemoryBarrier read = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
	vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &read, 0, NULL, 0, NULL);
	vkCmdCopyBuffer(images.cmd, frame_storage(r)->handle, images.download, 1, &(VkBufferCopy){.size = sizeof expected});
	VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
	test_finish(&images);
	void    *data;
	VkDevice d = images.context.gpu.device;
	assert(vkMapMemory(d, images.memory, 0, VK_WHOLE_SIZE, 0, &data) == VK_SUCCESS);
	assert(!memcmp(expected, data, sizeof expected));
	vkUnmapMemory(d, images.memory);
}
