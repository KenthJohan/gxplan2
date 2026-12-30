/* Explicit Vulkan layer for the bounded single-device SDL demo and controls only.
 * One primary command buffer recorded at a time, no buffer resubmission.
 * Read timestamp pairs after the run so measurement never drains the queue
 * between frames. Ignore setup and download buffers without render passes. */
#include <vulkan/vk_layer.h>
#include <assert.h>
#include <stdbool.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifdef VRX_BENCH_EXTERNAL
#include <pthread.h>
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

#ifdef NDEBUG
#error The timestamp test requires assertions
#endif

#if defined(VRX_BENCH_RUNS) && !defined(VRX_BENCH_NO_DRAW_COUNTER)
#define VRX_BENCH_RUN_STAGES
#ifdef VRX_BENCH_SWEEP
enum { MAX_RECORDINGS = 4096,
	QUERIES           = 15 };
#else
enum { MAX_RECORDINGS = 4096,
	QUERIES           = 6 };
#endif
#elif defined(VRX_BENCH_VISIBILITY)
enum { MAX_RECORDINGS = 4096,
	QUERIES           = 4 };
#elif defined(VRX_BENCH_SPLIT)
enum { MAX_RECORDINGS = 4096,
	QUERIES           = 3 };
#elif defined(VRX_BENCH_STAGING)
enum { MAX_RECORDINGS = 16384,
	QUERIES           = 4 };
#else
enum { MAX_RECORDINGS = 4096,
	QUERIES           = 2 };
#endif
static PFN_vkGetInstanceProcAddr next_instance;
static PFN_vkGetDeviceProcAddr   next_device;
static VkInstance                instance;
static VkDevice                  device;
static VkQueryPool               pool;
static VkCommandBuffer           active;
static double                    ns_per_tick;
static uint64_t                  mask;
static uint32_t                  recordings;
static unsigned                  rendered[MAX_RECORDINGS];

#define DEVICE_FN(name)   ((PFN_vk##name)next_device(device, "vk" #name))
#define INSTANCE_FN(name) ((PFN_vk##name)next_instance(instance, "vk" #name))

#ifdef VRX_BENCH_EFFECT
/* Untimed combined audit. The first target must remain unexported. */
static VkQueryPool occlusion;
static uint32_t    first_draws[MAX_RECORDINGS];
static bool        omit_effect;

static void VKAPI_CALL effect_draw(VkCommandBuffer cmd, uint32_t indices, uint32_t instances,
uint32_t first, int32_t base, uint32_t instance_base)
{
	assert(cmd == active && rendered[recordings]);
	bool effect = rendered[recordings] == 1;
	if (effect) {
		assert(indices == 3 && instances == 1 && !first && !base && !instance_base);
		assert(!first_draws[recordings]);
		DEVICE_FN(CmdBeginQuery)
		(cmd, occlusion, recordings, 0);
	}
	if (!effect || !omit_effect) {
		DEVICE_FN(CmdDrawIndexed)
		(cmd, indices, instances, first, base, instance_base);
		first_draws[recordings] += effect;
	}
	if (effect)
		DEVICE_FN(CmdEndQuery)
	(cmd, occlusion, recordings);
}
#endif

#if defined(VRX_BENCH_EXTERNAL) && defined(VRX_BENCH_AUDIT)
#define EXTERNAL_AUDIT
#include "external_audit.h"
#endif

#ifdef VRX_BENCH_SCALING
#ifndef VRX_BENCH_NO_DRAW_COUNTER
static PFN_vkCmdDrawIndexed next_draw;
static uint32_t             draws[MAX_RECORDINGS];
static uint64_t             instances[MAX_RECORDINGS];

static PFN_vkCmdDrawIndexedIndirect next_indirect;
static uint32_t                     indirect_calls[MAX_RECORDINGS];
#ifdef VRX_BENCH_RUN_STAGES
static uint32_t        counted_calls[MAX_RECORDINGS];
static void VKAPI_CALL draw_counted(VkCommandBuffer cmd, VkBuffer args, VkDeviceSize offset, VkBuffer counter, VkDeviceSize start, uint32_t capacity, uint32_t stride)
{
	assert(cmd == active && args == counter && start + 8 == offset && !(start % 4) && capacity && stride == 20);
	++indirect_calls[recordings];
	++counted_calls[recordings];
	// The device word is unavailable here. Count the submitted upper bound.
	draws[recordings] += capacity;
	DEVICE_FN(CmdDrawIndexedIndirectCount)
	(cmd, args, offset, counter, start, capacity, stride);
}
#endif
static void VKAPI_CALL draw_indirect(VkCommandBuffer cmd, VkBuffer args, VkDeviceSize offset, uint32_t count, uint32_t stride)
{
	assert(cmd == active && !(offset % 4) && count && (count == 1 || stride == 20));
	++indirect_calls[recordings];
	draws[recordings] += count;
	next_indirect(cmd, args, offset, count, stride);
}

static void VKAPI_CALL draw_indexed(VkCommandBuffer cmd, uint32_t indices, uint32_t count,
uint32_t first, int32_t base, uint32_t instance_base)
{
	assert(cmd == active && indices == 3 && !instance_base);
#ifdef VRX_BENCH_EXTERNAL
	assert(first % 3 == 0 && base >= 0 && base % 3 == 0);
#else
	assert(!first && !base);
#endif
#ifdef EXTERNAL_AUDIT
	audit_draw(draws[recordings], first, base);
#endif
	++draws[recordings];
	instances[recordings] += count;
	next_draw(cmd, indices, count, first, base, instance_base);
}
#endif
#endif

static uint32_t regions[MAX_RECORDINGS];
static uint64_t transferred[MAX_RECORDINGS];

#ifdef VRX_BENCH_AUDIT
/* Count native state only in the untimed audit process. */
static uint32_t pipelines[MAX_RECORDINGS], sets[MAX_RECORDINGS], vertices[MAX_RECORDINGS], indices[MAX_RECORDINGS];

static void VKAPI_CALL bind_pipeline(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipeline pipeline)
{
	++pipelines[recordings];
	DEVICE_FN(CmdBindPipeline)
	(cmd, point, pipeline);
}
static void VKAPI_CALL bind_sets(VkCommandBuffer cmd, VkPipelineBindPoint point, VkPipelineLayout layout, uint32_t first, uint32_t count, const VkDescriptorSet *bindings, uint32_t offsets, const uint32_t *dynamic)
{
#ifdef EXTERNAL_AUDIT
	if (audit.direct) {
		assert(!first && count == 4 && offsets == !audit.push);
		if (!audit.push)
			assert(*dynamic == (draws[recordings] % audit.per_page) * audit.stride);
	}
#endif
	sets[recordings] += count;
	DEVICE_FN(CmdBindDescriptorSets)
	(cmd, point, layout, first, count, bindings, offsets, dynamic);
}
static void VKAPI_CALL bind_vertices(VkCommandBuffer cmd, uint32_t first, uint32_t count, const VkBuffer *buffers, const VkDeviceSize *offsets)
{
#ifdef EXTERNAL_AUDIT
	if (audit.enabled) {
		assert(!first && count == 1 && *buffers == audit.vertices);
		audit.vertex = *offsets;
	}
#endif
	vertices[recordings] += count;
	DEVICE_FN(CmdBindVertexBuffers)
	(cmd, first, count, buffers, offsets);
}
static void VKAPI_CALL bind_indices(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, VkIndexType type)
{
#ifdef EXTERNAL_AUDIT
	if (audit.enabled) {
		assert(type == VK_INDEX_TYPE_UINT16 && buffer == audit.indices);
		audit.index = offset;
	}
#endif
	++indices[recordings];
	DEVICE_FN(CmdBindIndexBuffer)
	(cmd, buffer, offset, type);
}
#endif

static VkResult VKAPI_CALL create_instance(const VkInstanceCreateInfo *info, const VkAllocationCallbacks *allocator, VkInstance *out)
{
	VkLayerInstanceCreateInfo *link = (void *)info->pNext;
	while (link && (link->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO || link->function != VK_LAYER_LINK_INFO))
		link = (void *)link->pNext;
	assert(link);
	next_instance               = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	link->u.pLayerInfo          = link->u.pLayerInfo->pNext;
	PFN_vkCreateInstance create = (PFN_vkCreateInstance)next_instance(NULL, "vkCreateInstance");
	VkResult             result = create(info, allocator, out);
	if (result == VK_SUCCESS)
		instance = *out;
	return result;
}

static VkResult VKAPI_CALL create_device(VkPhysicalDevice physical, const VkDeviceCreateInfo *info,
const VkAllocationCallbacks *allocator, VkDevice *out)
{
	VkLayerDeviceCreateInfo *link = (void *)info->pNext;
	while (link && (link->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO || link->function != VK_LAYER_LINK_INFO))
		link = (void *)link->pNext;
	assert(link && !device);
	next_device        = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
	link->u.pLayerInfo = link->u.pLayerInfo->pNext;
	VkResult result    = INSTANCE_FN(CreateDevice)(physical, info, allocator, out);
	if (result != VK_SUCCESS)
		return result;
	device = *out;
#if defined(VRX_BENCH_SCALING) && !defined(VRX_BENCH_NO_DRAW_COUNTER)
	next_draw     = DEVICE_FN(CmdDrawIndexed);
	next_indirect = DEVICE_FN(CmdDrawIndexedIndirect);
	assert(next_draw);
#endif
	VkPhysicalDeviceProperties props;
	INSTANCE_FN(GetPhysicalDeviceProperties)
	(physical, &props);
#ifdef VRX_BENCH_SCALING
	assert(props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU);
#endif
#ifdef EXTERNAL_AUDIT
	audit_init(&props.limits);
	INSTANCE_FN(GetPhysicalDeviceMemoryProperties)
	(physical, &audit.memory);
#endif
	ns_per_tick = props.limits.timestampPeriod;
	uint32_t n  = 0;
	INSTANCE_FN(GetPhysicalDeviceQueueFamilyProperties)
	(physical, &n, NULL);
	VkQueueFamilyProperties queues[n];
	INSTANCE_FN(GetPhysicalDeviceQueueFamilyProperties)
	(physical, &n, queues);
	uint32_t bits = queues[info->pQueueCreateInfos[0].queueFamilyIndex].timestampValidBits;
	assert(bits && ns_per_tick > 0);
	mask                       = UINT64_MAX >> (64 - bits);
	VkQueryPoolCreateInfo desc = {
	.sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
	.queryType  = VK_QUERY_TYPE_TIMESTAMP,
	.queryCount = MAX_RECORDINGS * QUERIES,
	};
	assert(DEVICE_FN(CreateQueryPool)(device, &desc, NULL, &pool) == VK_SUCCESS);
#ifdef VRX_BENCH_EFFECT
	desc.queryType  = VK_QUERY_TYPE_OCCLUSION;
	desc.queryCount = MAX_RECORDINGS;
	assert(DEVICE_FN(CreateQueryPool)(device, &desc, NULL, &occlusion) == VK_SUCCESS);
	omit_effect = getenv("VRX_OMIT_EFFECT") != NULL;
#endif
	printf("timestamp_device=%s\n", props.deviceName);
#ifdef VRX_BENCH_RUNS
	const VkPhysicalDeviceFeatures *enabled = info->pEnabledFeatures;
	bool                            count   = false;
	for (const VkBaseInStructure *p = info->pNext; p; p = p->pNext) {
		if (p->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2)
			enabled = &((const VkPhysicalDeviceFeatures2 *)p)->features;
		if (p->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
			count = ((const VkPhysicalDeviceVulkan12Features *)p)->drawIndirectCount;
	}
	assert(enabled);
	printf("vendor=%u device=%u driver=%u limit=%u multi=%u first=%u count=%u\n", props.vendorID, props.deviceID, props.driverVersion, props.limits.maxDrawIndirectCount, enabled->multiDrawIndirect, enabled->drawIndirectFirstInstance, count);
#endif
	return VK_SUCCESS;
}

#ifdef VRX_BENCH_EXTERNAL
/* One serial Vulkan device. Track requests, including unused suballocation
 * capacity, independently of process RSS and useful frame bytes. */
static struct {
	VkDeviceMemory handle;
	VkDeviceSize   size;
#ifdef EXTERNAL_AUDIT
	uint32_t type;
#endif
} allocations[16384];
static unsigned allocation_count;
static uint64_t live_bytes, peak_bytes;

uint64_t peak_device_bytes(void)
{
	return peak_bytes;
}

unsigned buffer_flags(VkBuffer buffer)
{
#ifdef EXTERNAL_AUDIT
	return source_flags(buffer);
#else
	(void)buffer;
	return UINT32_MAX;
#endif
}

#ifdef EXTERNAL_AUDIT
static VkResult VKAPI_CALL bind_memory(VkDevice dev, VkBuffer buffer, VkDeviceMemory allocation, VkDeviceSize offset)
{
	VkResult result = DEVICE_FN(BindBufferMemory)(dev, buffer, allocation, offset);
	if (result == VK_SUCCESS) {
		unsigned i = 0;
		while (i < allocation_count && allocations[i].handle != allocation)
			++i;
		assert(i < allocation_count && audit.used < 16384);
		audit.bindings[audit.used].buffer  = buffer;
		audit.bindings[audit.used++].flags = audit.memory.memoryTypes[allocations[i].type].propertyFlags;
	}
	return result;
}
#endif

static VkResult VKAPI_CALL allocate_memory(VkDevice dev, const VkMemoryAllocateInfo *info,
const VkAllocationCallbacks *allocator, VkDeviceMemory *out)
{
	VkResult result = DEVICE_FN(AllocateMemory)(dev, info, allocator, out);
	if (result == VK_SUCCESS) {
		assert(allocation_count < 16384);
#ifdef EXTERNAL_AUDIT
		allocations[allocation_count].type = info->memoryTypeIndex;
#endif
		allocations[allocation_count].handle = *out;
		allocations[allocation_count++].size = info->allocationSize;
		live_bytes += info->allocationSize;
		if (live_bytes > peak_bytes)
			peak_bytes = live_bytes;
	}
	return result;
}

static void VKAPI_CALL free_memory(VkDevice dev, VkDeviceMemory handle, const VkAllocationCallbacks *allocator)
{
	if (handle) {
		unsigned i = 0;
		while (i < allocation_count && allocations[i].handle != handle)
			++i;
		assert(i < allocation_count);
		live_bytes -= allocations[i].size;
		allocations[i] = allocations[--allocation_count];
	}
	DEVICE_FN(FreeMemory)
	(dev, handle, allocator);
}

uint64_t retained_device_bytes(void)
{
	uint64_t bytes = 0;
	for (unsigned i = 0; i < allocation_count; i++)
		bytes += allocations[i].size;
	return bytes;
}

/* bgfx may submit the empty flush frame concurrently with the host's
 * idle wait. Serialize external access to its single graphics queue. */
static VkResult VKAPI_CALL submit_queue(VkQueue queue, uint32_t count, const VkSubmitInfo *info, VkFence fence)
{
	pthread_mutex_lock(&queue_lock);
	VkResult result = DEVICE_FN(QueueSubmit)(queue, count, info, fence);
	pthread_mutex_unlock(&queue_lock);
	return result;
}

/* The benchmark links this layer so both APIs use the same completion
 * boundary. Called only between submissions on the sole render thread. */
void wait_device(void)
{
	pthread_mutex_lock(&queue_lock);
	assert(device && DEVICE_FN(DeviceWaitIdle)(device) == VK_SUCCESS);
	pthread_mutex_unlock(&queue_lock);
}
#endif

static VkResult VKAPI_CALL begin(VkCommandBuffer cmd, const VkCommandBufferBeginInfo *info)
{
	assert(!active && recordings < MAX_RECORDINGS);
	VkResult result = DEVICE_FN(BeginCommandBuffer)(cmd, info);
	if (result == VK_SUCCESS) {
		active = cmd;
		DEVICE_FN(CmdResetQueryPool)
		(cmd, pool, recordings * QUERIES, QUERIES);
		DEVICE_FN(CmdWriteTimestamp)
		(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool, recordings * QUERIES);
	}
	return result;
}

#ifdef VRX_BENCH_STAGING
/* All uploads precede the single render pass. Use the same device stage
 * on both sides. Include intervening transfer barriers and queue stalls. */
static void copy_stamp(VkCommandBuffer cmd, unsigned offset)
{
	DEVICE_FN(CmdWriteTimestamp)
	(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, pool, recordings * QUERIES + offset);
}
#endif

#ifdef VRX_BENCH_VISIBILITY
static unsigned dispatches[MAX_RECORDINGS];

static void VKAPI_CALL visibility_dispatch(VkCommandBuffer cmd, uint32_t x, uint32_t y, uint32_t z)
{
	assert(cmd == active && !rendered[recordings]);
#if defined(VRX_BENCH_SWEEP) && defined(VRX_BENCH_RUN_STAGES)
	unsigned index = dispatches[recordings]++;
	assert(index < 6 && x && y == 1 && z == 1);
	unsigned first = recordings * QUERIES + 3 + 2 * index;
	DEVICE_FN(CmdWriteTimestamp)
	(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, first);
	DEVICE_FN(CmdDispatch)
	(cmd, x, y, z);
	DEVICE_FN(CmdWriteTimestamp)
	(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, first + 1);
#else
	if (!dispatches[recordings]++) {
		DEVICE_FN(CmdWriteTimestamp)
		(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, recordings * QUERIES + 3);
	}
#ifdef VRX_BENCH_RUN_STAGES
	if (dispatches[recordings] == 3)
		DEVICE_FN(CmdWriteTimestamp)
	(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, recordings * QUERIES + 4);
#endif
	DEVICE_FN(CmdDispatch)
	(cmd, x, y, z);
#ifdef VRX_BENCH_RUN_STAGES
	if (dispatches[recordings] == 4)
		DEVICE_FN(CmdWriteTimestamp)
	(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, recordings * QUERIES + 5);
#endif
#endif
}
#endif

static void mark_render(VkCommandBuffer cmd)
{
	assert(cmd == active);
#ifdef VRX_BENCH_STAGING
	if (!rendered[recordings] && regions[recordings])
		copy_stamp(cmd, 3);
#endif
#ifdef VRX_BENCH_SPLIT
	/* End of pre-render commands, including barriers and transitions.
	 * Measure the cost against the original pair of timestamps. */
	if (!rendered[recordings]) {
		DEVICE_FN(CmdWriteTimestamp)
		(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, recordings * QUERIES + 2);
	}
#endif
#ifdef VRX_BENCH_EFFECT
	if (!rendered[recordings])
		DEVICE_FN(CmdResetQueryPool)
	(cmd, occlusion, recordings, 1);
#endif
	++rendered[recordings];
}

static void VKAPI_CALL dynamic_render(VkCommandBuffer cmd, const VkRenderingInfo *info)
{
	mark_render(cmd);
	DEVICE_FN(CmdBeginRendering)
	(cmd, info);
}

static void VKAPI_CALL render(VkCommandBuffer cmd, const VkRenderPassBeginInfo *info, VkSubpassContents contents)
{
	mark_render(cmd);
	DEVICE_FN(CmdBeginRenderPass)
	(cmd, info, contents);
}

static void VKAPI_CALL copy_buffer(VkCommandBuffer cmd, VkBuffer src, VkBuffer dst, uint32_t count, const VkBufferCopy *copies)
{
	assert(cmd == active);
#if defined(VRX_BENCH_STAGING) || defined(VRX_BENCH_SPLIT)
	assert(!rendered[recordings]);
#endif
#ifdef VRX_BENCH_STAGING
	if (!regions[recordings])
		copy_stamp(cmd, 2);
#endif
#ifdef EXTERNAL_AUDIT
	audit_copy(src, dst, count, copies);
#endif
	regions[recordings] += count;
	for (uint32_t i = 0; i < count; ++i)
		transferred[recordings] += copies[i].size;
	DEVICE_FN(CmdCopyBuffer)
	(cmd, src, dst, count, copies);
}

static VkResult VKAPI_CALL end(VkCommandBuffer cmd)
{
	assert(cmd == active);
#ifdef VRX_BENCH_STAGING
	if (!rendered[recordings] && regions[recordings])
		copy_stamp(cmd, 3);
#endif
	DEVICE_FN(CmdWriteTimestamp)
	(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, recordings * QUERIES + 1);
	++recordings;
	active = NULL;
	return DEVICE_FN(EndCommandBuffer)(cmd);
}

static void VKAPI_CALL destroy(VkDevice dev, const VkAllocationCallbacks *allocator)
{
	assert(dev == device && DEVICE_FN(DeviceWaitIdle)(device) == VK_SUCCESS);
	unsigned frame = 0;
#ifdef VRX_BENCH_SCALING
	uint64_t previous_end = 0;
#endif
	for (uint32_t i = 0; i < recordings; ++i) {
#ifdef VRX_BENCH_STAGING
		uint64_t copy_ns = 0;
		if (regions[i]) {
			uint64_t pair[2];
			assert(DEVICE_FN(GetQueryPoolResults)(device, pool, i * QUERIES + 2, 2, sizeof(pair), pair, sizeof(*pair), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
			copy_ns = (uint64_t)(((pair[1] - pair[0]) & mask) * ns_per_tick);
			if (!rendered[i] && !frame)
				printf("initial_regions=%u bytes=%" PRIu64 " gpu_copy_ns=%" PRIu64 "\n", regions[i], transferred[i], copy_ns);
		}
#endif
		if (!rendered[i])
			continue;
		uint64_t ticks[2];
		assert(DEVICE_FN(GetQueryPoolResults)(device, pool, i * QUERIES, 2, sizeof(ticks), ticks, sizeof(*ticks), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
		uint64_t ns = (uint64_t)(((ticks[1] - ticks[0]) & mask) * ns_per_tick);
		printf("gpu_frame=%u gpu_ns=%" PRIu64 " regions=%u bytes=%" PRIu64, ++frame, ns, regions[i], transferred[i]);
#ifdef VRX_BENCH_PASSES
		printf(" native_passes=%u", rendered[i]);
#ifdef VRX_BENCH_EFFECT
		uint64_t samples = 0;
		if (first_draws[i] || omit_effect)
			assert(DEVICE_FN(GetQueryPoolResults)(device, occlusion, i, 1, sizeof(samples), &samples, sizeof(samples), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
		printf(" effect_draws=%u samples=%" PRIu64, first_draws[i], samples);
#endif
#endif
#ifdef VRX_BENCH_SPLIT
		uint64_t middle;
		assert(DEVICE_FN(GetQueryPoolResults)(device, pool, i * QUERIES + 2, 1, sizeof(middle), &middle, sizeof(middle), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
		uint64_t before    = (uint64_t)(((middle - ticks[0]) & mask) * ns_per_tick);
		uint64_t render_ns = (uint64_t)(((ticks[1] - middle) & mask) * ns_per_tick);
		printf(" pre_ns=%" PRIu64 " render_ns=%" PRIu64, before, render_ns);
#ifdef VRX_BENCH_VISIBILITY
		uint64_t start = middle;
		if (dispatches[i])
			assert(DEVICE_FN(GetQueryPoolResults)(device, pool, i * QUERIES + 3, 1, sizeof(start), &start, sizeof(start), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
#ifdef VRX_BENCH_RUN_STAGES
		if (dispatches[i]) {
#ifdef VRX_BENCH_SWEEP
			uint64_t stamps[12];
			unsigned count = dispatches[i] * 2;
			assert(count <= 12 && DEVICE_FN(GetQueryPoolResults)(device, pool, i * QUERIES + 3, count, sizeof stamps, stamps, sizeof *stamps, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
			uint64_t sync = 0;
			for (unsigned j = 0; j < count; j += 2) {
				printf(" dispatch%u_ns=%" PRIu64, j / 2, (uint64_t)(((stamps[j + 1] - stamps[j]) & mask) * ns_per_tick));
				sync += ((j + 2 == count ? middle : stamps[j + 2]) - stamps[j + 1]) & mask;
			}
			printf(" sync_ns=%" PRIu64 " counted_calls=%u", (uint64_t)(sync * ns_per_tick), counted_calls[i]);
#else
			uint64_t split[2];
			assert(dispatches[i] == 4 && DEVICE_FN(GetQueryPoolResults)(device, pool, i * QUERIES + 4, 2, sizeof split, split, sizeof(*split), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS);
			printf(" classify_ns=%" PRIu64 " scatter_ns=%" PRIu64 " sync_ns=%" PRIu64 " counted_calls=%u", (uint64_t)(((split[0] - start) & mask) * ns_per_tick), (uint64_t)(((split[1] - split[0]) & mask) * ns_per_tick), (uint64_t)(((middle - split[1]) & mask) * ns_per_tick), counted_calls[i]);
#endif
		}
#endif
		printf(" generation_ns=%" PRIu64 " dispatches=%u", (uint64_t)(((middle - start) & mask) * ns_per_tick), dispatches[i]);
#endif
#endif
#ifdef VRX_BENCH_STAGING
		printf(" gpu_copy_ns=%" PRIu64, copy_ns);
#endif
#ifdef VRX_BENCH_SCALING
		/* Consecutive render completions include queue gaps. Only use
		 * deltas within a continuous, warmed throughput series. */
		uint64_t interval = (uint64_t)(((ticks[1] - previous_end) & mask) * ns_per_tick);
		previous_end      = ticks[1];
#ifdef VRX_BENCH_AUDIT
#ifdef EXTERNAL_AUDIT
		PlacementAudit placement = audit.uploads[i];
		printf(" pairs=%u", placement.count);
		for (unsigned j = 0; j < placement.count; ++j) {
			UploadBucket b = placement.pairs[j];
			printf(" src%u=%u dst%u=%u regions%u=%u bytes%u=%" PRIu64, j, b.src, j, b.dst, j, b.regions, j, b.bytes);
		}
		printf(" addresses=%u storage_writes=%u uniform_writes=%u material_writes=%u pushes=%u per_page=%u", audit.checks[i], audit.writes[i], audit.uniforms[i], audit.images[i], audit.pushes[i], audit.per_page);
#endif
		printf(" vk_pipeline=%u vk_sets=%u vk_vertex=%u vk_index=%u", pipelines[i], sets[i], vertices[i], indices[i]);
#endif
#ifdef VRX_BENCH_EXTERNAL
		printf(" passes=%u", rendered[i]);
#endif
#ifndef VRX_BENCH_NO_DRAW_COUNTER
		if (indirect_calls[i])
			printf(" indirect_calls=%u", indirect_calls[i]);
		printf(" native_draws=%u native_instances=%" PRIu64 " end_interval_ns=%" PRIu64, draws[i], instances[i], interval);
#else
		printf(" end_interval_ns=%" PRIu64, interval);
#endif
#endif
		putchar('\n');
	}
#ifdef EXTERNAL_AUDIT
	for (unsigned i = 0; i < recordings; ++i)
		free(audit.uploads[i].pairs);
#endif
#ifdef VRX_BENCH_EFFECT
	DEVICE_FN(DestroyQueryPool)
	(device, occlusion, NULL);
#endif
	DEVICE_FN(DestroyQueryPool)
	(device, pool, NULL);
	DEVICE_FN(DestroyDevice)
	(device, allocator);
	device = VK_NULL_HANDLE;
}

static PFN_vkVoidFunction intercept(const char *name)
{
#define HOOK(symbol, fn)             \
	if (!strcmp(name, "vk" #symbol)) \
	return (PFN_vkVoidFunction)fn
#ifdef VRX_BENCH_EXTERNAL
	if (getenv("VRX_ASYNC_SUBMIT")) {
		HOOK(QueueSubmit, submit_queue);
	}
	HOOK(AllocateMemory, allocate_memory);
	HOOK(FreeMemory, free_memory);
#endif
	HOOK(BeginCommandBuffer, begin);
	HOOK(CmdCopyBuffer, copy_buffer);
#ifdef VRX_BENCH_VISIBILITY
	HOOK(CmdDispatch, visibility_dispatch);
#endif
	HOOK(CmdBeginRenderPass, render);
	HOOK(CmdBeginRendering, dynamic_render);
#ifdef VRX_BENCH_EFFECT
	HOOK(CmdDrawIndexed, effect_draw);
#endif
#ifdef VRX_BENCH_SCALING
#ifndef VRX_BENCH_NO_DRAW_COUNTER
	HOOK(CmdDrawIndexed, draw_indexed);
	HOOK(CmdDrawIndexedIndirect, draw_indirect);
#ifdef VRX_BENCH_RUN_STAGES
	HOOK(CmdDrawIndexedIndirectCount, draw_counted);
#endif
#endif
#ifdef VRX_BENCH_AUDIT
#ifdef EXTERNAL_AUDIT
	HOOK(BindBufferMemory, bind_memory);
	HOOK(UpdateDescriptorSets, update_sets);
	HOOK(CmdPushConstants, push_constants);
#endif
	HOOK(CmdBindPipeline, bind_pipeline);
	HOOK(CmdBindDescriptorSets, bind_sets);
	HOOK(CmdBindVertexBuffers, bind_vertices);
	HOOK(CmdBindIndexBuffer, bind_indices);
#endif
#endif
	HOOK(EndCommandBuffer, end);
	HOOK(DestroyDevice, destroy);
#undef HOOK
	return NULL;
}

static PFN_vkVoidFunction VKAPI_CALL get_device(VkDevice dev, const char *name)
{
	PFN_vkVoidFunction fn = intercept(name);
	return fn ? fn : next_device(dev, name);
}

static PFN_vkVoidFunction VKAPI_CALL get_instance(VkInstance inst, const char *name)
{
	if (!strcmp(name, "vkCreateInstance"))
		return (PFN_vkVoidFunction)create_instance;
	if (!strcmp(name, "vkCreateDevice"))
		return (PFN_vkVoidFunction)create_device;
	if (!strcmp(name, "vkGetDeviceProcAddr"))
		return (PFN_vkVoidFunction)get_device;
	PFN_vkVoidFunction fn = intercept(name);
	return fn ? fn : next_instance(inst, name);
}

VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *v)
{
	v->loaderLayerInterfaceVersion  = 2;
	v->pfnGetInstanceProcAddr       = get_instance;
	v->pfnGetDeviceProcAddr         = get_device;
	v->pfnGetPhysicalDeviceProcAddr = NULL;
	return VK_SUCCESS;
}
