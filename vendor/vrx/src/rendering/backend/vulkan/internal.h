#pragma once
#include "../internal.h"
#include "vrx/vrx_vulkan.h"
#include <SDL3/SDL_error.h>
#include <stdlib.h>

enum { VKX_SAMPLERS = 16 };

/* Private, selected before opening the registry. Only storage placement
 * varies. Cached bulk sources are read after successful validation. */
typedef enum {
	VKX_STAGING,
	VKX_LOCAL,
	VKX_DIRECT,
	VKX_COPY_LOCAL,
	VKX_COPY_DIRECT
} vkx_route_t;
typedef struct {
	vkx_route_t producers, records;
} vkx_placement_t;
vkx_placement_t vkx_storage_placement(vkx_route_t route, bool cpu_reads);
typedef struct {
	uint32_t host_regions, host_bytes, direct_regions, direct_bytes;
} vkx_upload_stats_t;

enum {
	VKX_DEVICE       = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
	VKX_HOST         = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
	VKX_MAPPED_LOCAL = VKX_HOST | VKX_DEVICE
};

static inline bool vkx_direct(vkx_route_t route)
{
	return route == VKX_DIRECT || route == VKX_COPY_DIRECT;
}

typedef struct {
	VkBuffer       handle;
	VkDeviceMemory memory;
	void          *mapped;
} vkx_buffer_t;

typedef struct {
	VkCommandPool      pool;
	VkCommandBuffer    cmd;
	VkFence            fence;
	vkx_buffer_t       staging, local, uniforms;
	vkx_upload_stats_t uploads;
	uint32_t           uniform_capacity, material_capacity, dispatch_capacity, generated_capacity;
	VkDescriptorPool   descriptors;
	VkDescriptorSet    storage_sets[VRX_BUFFER_SLOTS], uniform_set, *materials;
} vkx_slot_t;

typedef struct {
	VkImage     image;
	VkImageView view;
	VkSemaphore rendered;
} vkx_image_t;

typedef struct {
	vkx_image_t    target;
	VkDeviceMemory memory;
	VkExtent2D     extent;
	bool           alias;
} vkx_color_t;

void *vkx_create_color(void *, uint32_t, uint32_t, bool);
void *vkx_alias_color(void *, void *);
void  vkx_destroy_color(void *, void *);

typedef struct {
	VkSwapchainKHR handle;
	VkExtent2D     extent;
	uint32_t       count;
	vkx_image_t   *images;
} vkx_chain_t;

typedef struct {
	SDL_Window  *window;
	VkSurfaceKHR surface;
	vkx_chain_t  chain;
	bool         recreate;
	VkSemaphore  acquired[VRX_FRAMES_IN_FLIGHT];
} vkx_window_t;

typedef struct {
	vrx_vulkan_pipeline_t pipelines[VRX_BINDING_SLOTS];
	vrx_vulkan_material_t materials[VRX_BINDING_SLOTS];
} vkx_tables_t;

typedef struct {
	vrx_backend_state_t              base;
	vrx_vulkan_context_t             context;
	vrx_vulkan_views_t               views;
	VkInstance                       instance;
	VkDevice                         device;
	VkQueue                          queue;
	VkPhysicalDeviceLimits           limits;
	VkPhysicalDeviceMemoryProperties memory;
	VkDeviceMemory                   target_memory;
	bool                             owns_target;
	vkx_window_t                     windows[VRX_MAX_WINDOW_TARGETS];
	VkSurfaceFormatKHR               format;
	VkSemaphore                      unconsumed[VRX_MAX_WINDOW_TARGETS];
	uint32_t                         unconsumed_count;
	VkDescriptorSetLayout            storage, uniform, materials[VKX_SAMPLERS + 1];
	VkPipelineLayout                 layouts[VKX_SAMPLERS + 1];
	uint32_t                         alignment;
	vkx_placement_t                  placement;
	uint64_t                         extra_staging_budget, extra_staging_bytes;
	vkx_slot_t                       slots[VRX_FRAMES_IN_FLIGHT], setup;
	vkx_tables_t                     tables[];
} vkx_t;

static inline bool vkx_check(VkResult result, const char *operation)
{
	return result == VK_SUCCESS || SDL_SetError("VRX Vulkan %s failed (%d)", operation, result);
}
#define VKX(call) vkx_check((call), #call)

extern const vrx_backend_ops_t vkx_ops;
void                          *vkx_create_compute(vrx_backend_state_t *, const vrx_compute_desc_t *, const uint32_t local[3]);
void                           vkx_destroy_compute(void *, void *);
bool                           vkx_dispatch(const vrx_backend_t *, vkx_slot_t *, const vrx_t2cmd_dispatch_t *, uint32_t offset);
bool                           vkx_allocate_set(vkx_t *, vkx_slot_t *, VkDescriptorSetLayout, VkDescriptorSet *);
vkx_t                         *vkx_open(const vrx_vulkan_desc_t *, bool);
void                           vkx_close(vrx_backend_state_t *);
bool                           vkx_idle(vrx_backend_state_t *);
bool                           vkx_target(vkx_t *);
void                           vkx_release_target(vkx_t *);
void                           vkx_release_window(vrx_backend_state_t *, uint32_t);
bool                           vkx_acquire(vkx_t *, vkx_window_t *, uint32_t slot, uint32_t *, vkx_image_t *);
bool                           vkx_present(vkx_t *, vkx_window_t *, uint32_t);
bool                           vkx_memory(vkx_t *, VkMemoryRequirements, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred, VkDeviceMemory *);
bool                           vkx_buffer(vkx_t *, vkx_buffer_t *, VkDeviceSize, VkBufferUsageFlags, VkMemoryPropertyFlags);
void                           vkx_free(vkx_t *, vkx_buffer_t *);
void                          *vkx_create_buffer(void *, const vrx_buffer_desc_t *, vrx_resource_lifetime_t);
void                           vkx_destroy_buffer(void *, vrx_memory_class_t, void *);
bool                           vkx_layouts(vkx_t *);
void                           vkx_destroy_pipeline(void *, void *);
void                           vkx_destroy_material(void *, void *);
bool                           vkx_prepare(vkx_t *, vkx_slot_t *, const vrx_validated_frame_t *);
bool                           vkx_replay(const vrx_backend_t *, const vrx_validated_frame_t *, const vkx_image_t *);
void                           vkx_transfer_barrier(VkCommandBuffer);
bool                           vkx_bind_storage(vkx_t *, vkx_slot_t *, VkPipelineLayout, uint32_t, VkBuffer, VkBuffer);
bool                           vkx_bind_material(vkx_t *, vkx_slot_t *, VkPipelineLayout, uint32_t);
