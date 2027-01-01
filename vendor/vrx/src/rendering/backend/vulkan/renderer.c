#include "internal.h"
#include <string.h>

static vkx_t *native(vrx_backend_t *b)
{
	if (b->state->ops != &vkx_ops) {
		SDL_SetError("VRX backend does not use native Vulkan");
		return NULL;
	}
	return (vkx_t *)b->state;
}

vrx_renderer_t *vrx_vulkan_create(const vrx_vulkan_desc_t *d)
{
	vkx_t *s = vkx_open(d, true);
	return s ? vrx_renderer_open(&s->base, &d->renderer) : NULL;
}

bool vrx_vulkan_init(vrx_backend_t *b, const vrx_vulkan_desc_t *d)
{
	if (!b)
		return SDL_SetError("Missing VRX backend");
	*b       = (vrx_backend_t){0};
	vkx_t *s = vkx_open(d, false);
	return s && vrx_backend_open(b, &s->base, &d->renderer.limits, d->renderer.max_instances_per_draw);
}

vrx_vulkan_views_t *vrx_vulkan_views(vrx_backend_t *b)
{
	vkx_t *s = native(b);
	return s ? &s->views : NULL;
}

const vrx_vulkan_context_t *vrx_vulkan_backend_context(vrx_backend_t *b)
{
	vkx_t *s = native(b);
	return s ? &s->context : NULL;
}

const vrx_vulkan_context_t *vrx_vulkan_context(vrx_renderer_t *r)
{
	return vrx_vulkan_backend_context(&r->backend);
}

bool vrx_vulkan_backend_import_buffer(vrx_backend_t *b, VkBuffer buffer, const vrx_buffer_desc_t *d, vrx_buffer_handle_t *out)
{
	if (!native(b))
		return false;
	if (!buffer)
		return SDL_SetError("Missing borrowed Vulkan buffer");
	vkx_buffer_t *ref = calloc(1, sizeof(*ref));
	if (!ref)
		return SDL_OutOfMemory();
	ref->handle = buffer;
	if (vrx_registry_import(b->resources, ref, free, d, out))
		return true;
	free(ref);
	return SDL_SetError("VRX Vulkan buffer import failed");
}

bool vrx_vulkan_import_buffer(vrx_renderer_t *r, VkBuffer buffer, const vrx_buffer_desc_t *d, vrx_buffer_handle_t *out)
{
	return vrx_vulkan_backend_import_buffer(&r->backend, buffer, d, out);
}

void vkx_destroy_material(void *context, void *pairs)
{
	(void)context;
	free(pairs);
}

bool vrx_vulkan_material(vrx_renderer_t *r, const vrx_vulkan_material_t *d, vrx_material_handle_t *out)
{
	vkx_t *s = native(&r->backend);
	if (!s)
		return false;
	if (!d || !out || d->count > VKX_SAMPLERS || (d->count && !d->pairs))
		return SDL_SetError("Invalid VRX Vulkan material");
	for (uint32_t i = 0; i < d->count; i++)
		if (!d->pairs[i].view || !d->pairs[i].sampler)
			return SDL_SetError("Missing Vulkan view or sampler");
	vrx_vulkan_pair_t *pairs = NULL;
	if (d->count) {
		pairs = malloc(d->count * sizeof(*pairs));
		if (!pairs)
			return SDL_OutOfMemory();
		memcpy(pairs, d->pairs, d->count * sizeof(*pairs));
	}
	vrx_material_views_t copied = {d->views, d->count};
	uint64_t             id     = vrx_pool_register(&r->bindings.materials, pairs, &copied);
	if (!id) {
		free(pairs);
		return SDL_SetError("Invalid texture views or unavailable Vulkan material allocation");
	}
	s->tables->materials[vrx_binding_slot(id)] = (vrx_vulkan_material_t){.pairs = pairs, .count = d->count, .views = copied.views};
	out->id                                    = id;
	return true;
}

static bool set_layout(vkx_t *s, VkDescriptorType type, VkShaderStageFlags stages, unsigned count, VkDescriptorSetLayout *out)
{
	VkDescriptorSetLayoutBinding bindings[VKX_SAMPLERS];
	for (unsigned i = 0; i < count; ++i)
		bindings[i] = (VkDescriptorSetLayoutBinding){i, type, 1, stages, NULL};
	VkDescriptorSetLayoutCreateInfo info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = count, .pBindings = bindings};
	return VKX(vkCreateDescriptorSetLayout(s->device, &info, NULL, out));
}

bool vkx_layouts(vkx_t *s)
{
	if (!set_layout(s, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT, 2, &s->storage) ||
	    !set_layout(s, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VK_SHADER_STAGE_VERTEX_BIT, 1, &s->uniform))
		return false;
	for (unsigned i = 0; i <= VKX_SAMPLERS; i++) {
		if (!set_layout(s, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, i, &s->materials[i]))
			return false;
		VkDescriptorSetLayout      sets[] = {s->storage, s->uniform, s->materials[i]};
		VkPipelineLayoutCreateInfo info   = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 3, .pSetLayouts = sets};
		if (!VKX(vkCreatePipelineLayout(s->device, &info, NULL, &s->layouts[i])))
			return false;
	}
	return true;
}

static bool graphics_pipeline(vkx_t *s, const vrx_vulkan_pipeline_desc_t *d, VkShaderModule vs, VkShaderModule fs, VkPipeline *out)
{
	VkPipelineShaderStageCreateInfo stages[] = {
	{.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
	{.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"}};
	VkVertexInputBindingDescription        binding   = {0, d->stride, VK_VERTEX_INPUT_RATE_VERTEX};
	VkPipelineVertexInputStateCreateInfo   vertex    = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
	     .vertexBindingDescriptionCount                        = 1,
	     .pVertexBindingDescriptions                           = &binding,
	     .vertexAttributeDescriptionCount                      = d->attribute_count,
	     .pVertexAttributeDescriptions                         = d->attributes};
	VkPipelineInputAssemblyStateCreateInfo assembly  = {.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
	VkPipelineViewportStateCreateInfo      viewport  = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
	VkPipelineRasterizationStateCreateInfo raster    = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
	VkPipelineMultisampleStateCreateInfo   samples   = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
	VkPipelineColorBlendAttachmentState    color     = {.colorWriteMask = 0xf};
	VkPipelineColorBlendStateCreateInfo    blend     = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &color};
	VkDynamicState                         states[]  = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
	VkPipelineDynamicStateCreateInfo       dynamic   = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = states};
	VkPipelineRenderingCreateInfo          rendering = {
	         .sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
	         .colorAttachmentCount    = 1,
	         .pColorAttachmentFormats = &s->format.format};
	VkGraphicsPipelineCreateInfo info = {
	.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
	.pNext               = &rendering,
	.stageCount          = 2,
	.pStages             = stages,
	.pVertexInputState   = &vertex,
	.pInputAssemblyState = &assembly,
	.pViewportState      = &viewport,
	.pRasterizationState = &raster,
	.pMultisampleState   = &samples,
	.pColorBlendState    = &blend,
	.pDynamicState       = &dynamic,
	.layout              = s->layouts[d->samplers]};
	return VKX(vkCreateGraphicsPipelines(s->device, VK_NULL_HANDLE, 1, &info, NULL, out));
}

static bool shader(vkx_t *s, const uint32_t *code, size_t size, VkShaderModule *out)
{
	if (!code || size < 20 || size % 4 || code[0] != 0x07230203)
		return SDL_SetError("Invalid VRX SPIR-V module");
	VkShaderModuleCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code};
	return VKX(vkCreateShaderModule(s->device, &info, NULL, out));
}

bool vrx_vulkan_build_pipeline(vrx_backend_t *b, const vrx_vulkan_pipeline_desc_t *d, vrx_vulkan_pipeline_t *out)
{
	vkx_t *s = native(b);
	if (!s)
		return false;
	if (!d || !out || !vrx_pipeline_layout(d->instances) || d->samplers > VKX_SAMPLERS || !d->stride || d->stride % 4 || d->stride > s->limits.maxVertexInputBindingStride ||
	    d->attribute_count > s->limits.maxVertexInputAttributes || (d->attribute_count && !d->attributes))
		return SDL_SetError("Invalid VRX Vulkan pipeline");
	for (uint32_t i = 0; i < d->attribute_count; ++i) {
		const VkVertexInputAttributeDescription *a = &d->attributes[i];
		if (a->binding || a->location >= s->limits.maxVertexInputAttributes || a->offset >= d->stride || a->offset > s->limits.maxVertexInputAttributeOffset)
			return SDL_SetError("Invalid VRX Vulkan vertex attribute");
		for (uint32_t j = 0; j < i; ++j)
			if (d->attributes[j].location == a->location)
				return SDL_SetError("Duplicate Vulkan vertex location");
		VkFormatProperties format;
		vkGetPhysicalDeviceFormatProperties(s->context.gpu.physical, a->format, &format);
		if (!(format.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))
			return SDL_SetError("Unsupported Vulkan vertex format");
	}
	VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
	VkPipeline     p;
	bool           ok = shader(s, d->vertex, d->vertex_bytes, &vs) && shader(s, d->fragment, d->fragment_bytes, &fs) && graphics_pipeline(s, d, vs, fs, &p);
	vkDestroyShaderModule(s->device, vs, NULL);
	vkDestroyShaderModule(s->device, fs, NULL);
	if (ok)
		*out = (vrx_vulkan_pipeline_t){p, d->stride, d->samplers, d->instances};
	return ok;
}

void vkx_destroy_pipeline(void *context, void *native_pipeline)
{
	vkx_t                 *s = context;
	vrx_vulkan_pipeline_t *p = native_pipeline;
	vkDestroyPipeline(s->device, p->pipeline, NULL);
	free(p);
}

bool vrx_vulkan_pipeline(vrx_renderer_t *r, const vrx_vulkan_pipeline_desc_t *d, vrx_pipeline_handle_t *out)
{
	if (!out)
		return SDL_SetError("Missing VRX pipeline output");
	vrx_vulkan_pipeline_t *p = malloc(sizeof(*p));
	if (!p)
		return SDL_OutOfMemory();
	if (!vrx_vulkan_build_pipeline(&r->backend, d, p)) {
		free(p);
		return false;
	}
	vkx_t   *s  = (vkx_t *)r->backend.state;
	uint64_t id = vrx_pool_register(&r->bindings.pipelines, p, NULL);
	if (!id) {
		vkx_destroy_pipeline(s, p);
		return SDL_SetError("VRX Vulkan pipeline allocation failed");
	}
	s->tables->pipelines[vrx_binding_slot(id)] = *p;
	out->id                                    = id;
	return true;
}
