/* Included by the single-device Vulkan test layer. Track implicit frees
 * on pool destruction as well as explicit command buffer releases. */
#include "vrx_gpu_rss.h"

typedef struct {
	VkCommandPool pool;
	unsigned      live;
} pool_usage_t;
static pool_usage_t     pools[64];
static unsigned         allocated, live, peak;
static VkPhysicalDevice adapter;
static VkCommandBuffer  render_handles[MAX_RECORDINGS];
static unsigned         render_count;

static void track_render(VkCommandBuffer cmd)
{
	for (unsigned i = 0; i < render_count; ++i)
		if (render_handles[i] == cmd)
			return;
	render_handles[render_count++] = cmd;
}

static pool_usage_t *usage(VkCommandPool pool)
{
	for (unsigned i = 0; i < 64; ++i)
		if (pools[i].pool == pool)
			return &pools[i];
	assert(0);
}

static VkResult VKAPI_CALL allocate_commands(VkDevice dev, const VkCommandBufferAllocateInfo *info, VkCommandBuffer *out)
{
	VkResult result = DEVICE_FN(AllocateCommandBuffers)(dev, info, out);
	if (result == VK_SUCCESS) {
		pool_usage_t *entry = NULL;
		for (unsigned i = 0; i < 64; ++i)
			if (pools[i].pool == info->commandPool)
				entry = &pools[i];
		if (!entry)
			entry = usage(VK_NULL_HANDLE);
		entry->pool = info->commandPool;
		entry->live += info->commandBufferCount;
		allocated += info->commandBufferCount;
		live += info->commandBufferCount;
		if (live > peak)
			peak = live;
	}
	return result;
}

static void VKAPI_CALL free_commands(VkDevice dev, VkCommandPool pool, uint32_t count, const VkCommandBuffer *buffers)
{
	for (unsigned i = 0; i < count; ++i)
		if (buffers[i]) {
			pool_usage_t *entry = usage(pool);
			assert(entry->live);
			--entry->live;
			--live;
		}
	DEVICE_FN(FreeCommandBuffers)
	(dev, pool, count, buffers);
}

static void VKAPI_CALL destroy_pool(VkDevice dev, VkCommandPool pool, const VkAllocationCallbacks *allocator)
{
	for (unsigned i = 0; i < 64; ++i)
		if (pools[i].pool == pool) {
			live -= pools[i].live;
			pools[i] = (pool_usage_t){0};
		}
	DEVICE_FN(DestroyCommandPool)
	(dev, pool, allocator);
}

void vrx_memory_sample(unsigned frame, unsigned slot, size_t capacity, int idle)
{
	VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
	VkPhysicalDeviceMemoryProperties2         props  = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &budget};
	INSTANCE_FN(GetPhysicalDeviceMemoryProperties2)
	(adapter, &props);
	uint64_t bytes[2] = {0};
	for (unsigned i = 0; i < props.memoryProperties.memoryHeapCount; ++i) {
		assert(budget.heapBudget[i]);
		bytes[!!(props.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)] += budget.heapUsage[i];
	}
	printf("memory=%u slot=%u capacity_B=%zu idle=%d allocated=%u live=%u peak=%u local_B=%" PRIu64 " other_B=%" PRIu64 " render_handles=%u rss_B=%lu\n",
	frame, slot, capacity, idle, allocated, live, peak, bytes[1], bytes[0], render_count, resident_bytes());
}
