/* A slot-zero device for the existing compiler fixtures. Only allocation,
 * registration and the Vulkan entry points are doubles. */
#include "recording.h"

static vkx_t                       device;
static vrx_vulkan_pipeline_t       pipelines[EFFECT_PIPELINE + 1];
static const vrx_vulkan_material_t materials[16];

static uint64_t ticks(void) { return 0; }
static bool     offscreen(const vrx_backend_state_t *s) { return s == &device.base; }

static bool pipeline(const void *context, uint32_t id, vrx_pipeline_inputs_t *out)
{
	const vrx_vulkan_views_t *views = context;
	if (id >= views->pipeline_count)
		return false;
	const vrx_vulkan_pipeline_t *p = views->pipelines + id;
	*out                           = (vrx_pipeline_inputs_t){p->stride, p->samplers, p->instances};
	return true;
}

static bool material(const void *context, uint32_t id, vrx_material_views_t *out)
{
	const vrx_vulkan_views_t *views = context;
	*out                            = (vrx_material_views_t){0};
	return id < views->material_count;
}

static void *create(void *context, const vrx_buffer_desc_t *desc, vrx_resource_lifetime_t lifetime)
{
	CHECK(context == &device && desc->memory == VRX_MEMORY_GPU);
	CHECK(lifetime == VRX_LIFETIME_FRAME || lifetime == VRX_LIFETIME_PERSISTENT);
	return calloc(1, sizeof(vkx_buffer_t));
}

static void destroy(void *context, vrx_memory_class_t memory, void *native)
{
	CHECK(context == &device && memory == VRX_MEMORY_GPU);
	free(native);
}

void label(const vrx_backend_t *b, vrx_buffer_handle_t id, Buffer name)
{
	vkx_buffer_t *buffer = vrx_registry_native(b->resources, id);
	CHECK(!buffer->handle);
	buffer->handle = (VkBuffer)(uintptr_t)name;
}

static bool slots(vrx_backend_t *b)
{
	CHECK(b->ring.uploads->limits.staging_bytes == ARENA);
	vkx_buffer_t *storage   = vrx_registry_frame(b->resources, VRX_FRAME_STORAGE);
	storage->handle         = (VkBuffer)FRAME;
	device.slots[0].cmd     = (VkCommandBuffer)&recording;
	device.slots[0].staging = (vkx_buffer_t){.handle = (VkBuffer)STAGING, .mapped = recording.staging};
	return true;
}

static void *map(vrx_backend_state_t *s, uint32_t slot)
{
	CHECK(s == &device.base && !slot);
	return device.slots[slot].staging.mapped;
}

static void unmap(vrx_backend_state_t *s, uint32_t slot)
{
	CHECK(s == &device.base && !slot);
}

static void close_device(vrx_backend_state_t *s)
{
	CHECK(s == &device.base);
	free(device.slots[0].materials);
}

static const vrx_backend_ops_t ops = {
.error           = SDL_SetError,
.offscreen       = offscreen,
.create_slots    = slots,
.map             = map,
.unmap           = unmap,
.close           = close_device,
.create_compute  = vkx_create_compute,
.destroy_compute = vkx_destroy_compute};

void test_backend_init(vrx_backend_t *b, uint32_t capacity)
{
	memset(&recording, 0, sizeof recording);
	memset(&device, 0, sizeof device);
	for (unsigned i = 0; i <= EFFECT_PIPELINE; ++i)
		pipelines[i] = (vrx_vulkan_pipeline_t){(VkPipeline)(uintptr_t)(i + 1), 20, 0, {1, STRIDE, STRIDE}};
	device.views                 = (vrx_vulkan_views_t){pipelines, EFFECT_PIPELINE + 1, materials, 16};
	device.device                = (VkDevice)&device;
	device.context.target.extent = (VkExtent2D){WIDTH, HEIGHT};
	device.alignment             = ALIGNMENT;
	device.storage               = (VkDescriptorSetLayout)1;
	device.uniform               = (VkDescriptorSetLayout)2;
	device.layouts[0]            = (VkPipelineLayout)1;
	device.base.ops              = &ops;
	device.base.caps             = (vrx_capabilities_t){
	            .offscreen = true, .max_instances_per_draw = CANDIDATES, .compute = {.groups = {16, 16, 16}, .local = {1, 1, 1}, .invocations = 1, .storage_bytes = ARENA * VRX_FRAMES_IN_FLIGHT}};
	device.base.device        = (vrx_device_t){.clock_ns = ticks, .context = &device.views, .pipeline = pipeline, .material = material};
	device.base.buffers       = (vrx_buffer_ops_t){.context = &device, .create = create, .destroy = destroy};
	vrx_frame_limits_t limits = test_limits(capacity);
	CHECK(vrx_backend_open(b, &device.base, &limits, 0));
}

vrx_buffer_handle_t test_buffer(vrx_backend_t *b, vrx_buffer_usage_t usage, uint32_t bytes)
{
	vrx_buffer_handle_t id;
	CHECK(vrx_buffer_create(b->resources, &(vrx_buffer_desc_t){bytes, usage, VRX_MEMORY_GPU, "fixture"}, &id));
	return id;
}

/* vkx_prepare requests a mapped uniform buffer for the validated frame. */
bool vkx_buffer(vkx_t *s, vkx_buffer_t *buffer, VkDeviceSize bytes, VkBufferUsageFlags usage, VkMemoryPropertyFlags flags)
{
	CHECK(s == &device && bytes <= sizeof recording.uniforms && usage == VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT && flags == VKX_HOST);
	*buffer = (vkx_buffer_t){.handle = (VkBuffer)UNIFORMS, .mapped = recording.uniforms};
	return true;
}

void vkx_free(vkx_t *s, vkx_buffer_t *buffer)
{
	CHECK(s == &device && !buffer->handle);
}

extern __typeof__(vkx_replay) vkx_first_index_replay;

void capture(const vrx_backend_t *b, const vrx_validated_frame_t *frame, bool first_index)
{
	const vkx_image_t target = {.image = (VkImage)1, .view = (VkImageView)1};
	if (first_index) {
		/* Fresh native recording, same staging bytes and validated list. */
		memset(&recording, 0, offsetof(Recording, staging));
		memset(recording.uniforms, 0, sizeof recording.uniforms);
	}
	CHECK(frame->slot == 0 && frame->targets <= 1 && !recording.count);
	CHECK(vkx_prepare(&device, device.slots, frame));
	CHECK((first_index ? vkx_first_index_replay : vkx_replay)(b, frame, &target));
}
