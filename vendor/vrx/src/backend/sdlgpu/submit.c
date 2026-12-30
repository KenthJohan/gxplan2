#include "internal.h"
#include "../../resources/transient.h"
#include <SDL3/SDL_timer.h>
#include <stdlib.h>
#include <string.h>

static bool offscreen(const vrx_backend_state_t *base)
{
	return ((const vrx_sdlgpu_state_t *)base)->views.offscreen_target != NULL;
}

static bool pipeline(const void *context, uint32_t id, vrx_pipeline_inputs_t *inputs)
{
	const vrx_sdlgpu_views_t *v = context;
	if (!v->pipelines || id >= v->pipeline_count)
		return false;
	const vrx_sdlgpu_pipeline_t *p = v->pipelines + id;
	*inputs                        = (vrx_pipeline_inputs_t){.instances = p->instances};
	return p->pipeline && vrx_pipeline_layout(p->instances);
}

static bool material(const void *context, uint32_t id, vrx_material_views_t *views)
{
	const vrx_sdlgpu_views_t *backend = context;
	if (!backend->materials || id >= backend->material_count)
		return false;
	const vrx_sdlgpu_material_t *m = backend->materials + id;
	*views                         = (vrx_material_views_t){m->views, m->fragment_sampler_count};
	return !views->count || m->fragment_samplers;
}

static vrx_sampler_pair_t pair(const void *context, uint32_t id, uint32_t slot)
{
	const vrx_sdlgpu_views_t    *backend = context;
	SDL_GPUTextureSamplerBinding binding = backend->materials[id].fragment_samplers[slot];
	return (vrx_sampler_pair_t){(uintptr_t)binding.texture, (uintptr_t)binding.sampler};
}

static void *create_buffer(void *device, const vrx_buffer_desc_t *desc, vrx_resource_lifetime_t lifetime)
{
	(void)lifetime;
	if (desc->memory == VRX_MEMORY_GPU) {
		/* Native storage includes the last transfer word. Logical bounds stay exact. */
		SDL_GPUBufferCreateInfo info = {.size = desc->byte_size <= UINT32_MAX - 3 ? vrx_transfer_bytes(desc->byte_size) : desc->byte_size};
		if (desc->usage & VRX_BUFFER_INDIRECT)
			info.usage |= SDL_GPU_BUFFERUSAGE_INDIRECT;
		if (desc->usage & VRX_BUFFER_VERTEX)
			info.usage |= SDL_GPU_BUFFERUSAGE_VERTEX;
		if (desc->usage & VRX_BUFFER_INDEX)
			info.usage |= SDL_GPU_BUFFERUSAGE_INDEX;
		if (desc->usage & VRX_BUFFER_STORAGE)
			info.usage |= SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
		if (desc->usage & VRX_BUFFER_COMPUTE)
			info.usage |= SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
		SDL_GPUBuffer *buffer = SDL_CreateGPUBuffer(device, &info);
		if (buffer && desc->debug_name)
			SDL_SetGPUBufferName(device, buffer, desc->debug_name);
		return buffer;
	}
	SDL_GPUTransferBufferCreateInfo info = {
	.usage = desc->memory == VRX_MEMORY_UPLOAD ? SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD : SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
	.size  = desc->byte_size,
	};
	return SDL_CreateGPUTransferBuffer(device, &info);
}

static void destroy_buffer(void *device, vrx_memory_class_t memory, void *native)
{
	if (memory == VRX_MEMORY_GPU)
		SDL_ReleaseGPUBuffer(device, native);
	else
		SDL_ReleaseGPUTransferBuffer(device, native);
}

static void *create_color(void *device, uint32_t width, uint32_t height, bool bgra)
{
	SDL_GPUTextureCreateInfo info = {
	.type = SDL_GPU_TEXTURETYPE_2D, .format = bgra ? SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = width, .height = height, .layer_count_or_depth = 1, .num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1};
	return SDL_CreateGPUTexture(device, &info);
}

static void destroy_color(void *device, void *native)
{
	SDL_ReleaseGPUTexture(device, native);
}

vrx_sdlgpu_output_t vrx_sdlgpu_output(vrx_output_t key)
{
	const vrx_transient_binding_t *b = vrx_transient_output(key);
	if (!b || vrx_registry_ops(key.resources)->create_color != create_color)
		return (vrx_sdlgpu_output_t){0};
	return b->storage.height ? (vrx_sdlgpu_output_t){.image = b->native} : (vrx_sdlgpu_output_t){.buffer = b->native};
}

static void *create_compute(vrx_backend_state_t *base, const vrx_compute_desc_t *d, const uint32_t local[3])
{
	SDL_GPUComputePipelineCreateInfo info = {
	.code                          = (const Uint8 *)d->code,
	.code_size                     = d->code_bytes,
	.entrypoint                    = "main",
	.format                        = SDL_GPU_SHADERFORMAT_SPIRV,
	.num_readonly_storage_buffers  = d->reads,
	.num_readwrite_storage_buffers = d->writes,
	.num_uniform_buffers           = 1,
	.threadcount_x                 = local[0],
	.threadcount_y                 = local[1],
	.threadcount_z                 = local[2],
	};
	return SDL_CreateGPUComputePipeline(((vrx_sdlgpu_state_t *)base)->device, &info);
}

static void destroy_compute(void *context, void *pipeline)
{
	SDL_ReleaseGPUComputePipeline(((vrx_sdlgpu_state_t *)context)->device, pipeline);
}

static void destroy_pipeline(void *context, void *pipeline)
{
	SDL_ReleaseGPUGraphicsPipeline(((vrx_sdlgpu_state_t *)context)->device, pipeline);
}

static void destroy_material(void *context, void *pairs)
{
	(void)context;
	free(pairs);
}

static vrx_initial_upload_t initialize_buffer(vrx_backend_state_t *base, void *dst, const void *data, uint32_t bytes)
{
	vrx_sdlgpu_state_t    *r      = (vrx_sdlgpu_state_t *)base;
	SDL_GPUDevice         *device = r->device;
	uint32_t               size   = vrx_transfer_bytes(bytes);
	SDL_GPUTransferBuffer *src    = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.size = size, .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD});
	if (!src)
		return VRX_UPLOAD_FAILED;
	uint8_t *mapped = SDL_MapGPUTransferBuffer(device, src, false);
	if (!mapped)
		goto fail;
	memcpy(mapped, data, bytes);
	memset(mapped + bytes, 0, size - bytes);
	SDL_UnmapGPUTransferBuffer(device, src);
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	if (!cmd)
		goto fail;
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	if (!pass) {
		SDL_CancelGPUCommandBuffer(cmd);
		goto fail;
	}
	SDL_UploadToGPUBuffer(pass, &(SDL_GPUTransferBufferLocation){src, 0}, &(SDL_GPUBufferRegion){dst, 0, size}, false);
	SDL_EndGPUCopyPass(pass);
	SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	if (!fence || !SDL_WaitForGPUFences(device, true, &fence, 1)) {
		r->pending_fence  = fence;
		r->pending_upload = src;
		return VRX_UPLOAD_PENDING;
	}
	SDL_ReleaseGPUFence(device, fence);
	SDL_ReleaseGPUTransferBuffer(device, src);
	return VRX_UPLOAD_COMPLETE;
fail:
	SDL_ReleaseGPUTransferBuffer(device, src);
	return VRX_UPLOAD_FAILED;
}

static bool create_slots(vrx_backend_t *b)
{
	vrx_backend_state_t            *base  = b->state;
	uint32_t                        bytes = b->ring.uploads->limits.staging_bytes;
	vrx_sdlgpu_state_t             *s     = (vrx_sdlgpu_state_t *)base;
	SDL_GPUTransferBufferCreateInfo info  = {.size = bytes, .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD};
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		s->transfers[i] = SDL_CreateGPUTransferBuffer(s->device, &info);
		if (!s->transfers[i])
			return false;
	}
	return true;
}

static void *map(vrx_backend_state_t *base, uint32_t slot)
{
	vrx_sdlgpu_state_t *s = (vrx_sdlgpu_state_t *)base;
	return SDL_MapGPUTransferBuffer(s->device, s->transfers[slot], false);
}

static void unmap(vrx_backend_state_t *base, uint32_t slot)
{
	vrx_sdlgpu_state_t *s = (vrx_sdlgpu_state_t *)base;
	SDL_UnmapGPUTransferBuffer(s->device, s->transfers[slot]);
}

static bool wait_slot(vrx_backend_state_t *base, uint32_t slot)
{
	vrx_sdlgpu_state_t *s = (vrx_sdlgpu_state_t *)base;
	if (!SDL_WaitForGPUFences(s->device, true, &s->fences[slot], 1))
		return false;
	SDL_ReleaseGPUFence(s->device, s->fences[slot]);
	s->fences[slot] = NULL;
	return true;
}

static bool idle(vrx_backend_state_t *base)
{
	return SDL_WaitForGPUIdle(((vrx_sdlgpu_state_t *)base)->device);
}

static void release_window(vrx_backend_state_t *base, uint32_t i)
{
	vrx_sdlgpu_state_t *s = (vrx_sdlgpu_state_t *)base;
	if (i || s->claimed)
		SDL_ReleaseWindowFromGPUDevice(s->device, s->windows[i]);
	s->windows[i] = NULL;
}

static void close_device(vrx_backend_state_t *base)
{
	vrx_sdlgpu_state_t *s = (vrx_sdlgpu_state_t *)base;
	if (s->pending_fence)
		SDL_ReleaseGPUFence(s->device, s->pending_fence);
	if (s->pending_upload)
		SDL_ReleaseGPUTransferBuffer(s->device, s->pending_upload);
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; ++i)
		if (s->transfers[i])
			SDL_ReleaseGPUTransferBuffer(s->device, s->transfers[i]);
	for (unsigned i = 0; i < VRX_MAX_WINDOW_TARGETS; ++i)
		if (s->windows[i])
			release_window(base, i);
	if (s->owned && s->device)
		SDL_DestroyGPUDevice(s->device);
	free(s);
}

static vrx_submission_t submit(const vrx_backend_t *b, const vrx_validated_frame_t *frame)
{
	vrx_sdlgpu_state_t   *s        = (vrx_sdlgpu_state_t *)b->state;
	SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(s->device);
	if (!commands)
		return VRX_NOT_SUBMITTED;
	SDL_GPUTexture *targets[VRX_MAX_WINDOW_TARGETS] = {s->views.offscreen_target};
	bool            execute                         = !frame->targets || s->views.offscreen_target;
	bool            ok                              = true;
	if (!s->views.offscreen_target) {
		for (unsigned i = 0; frame->targets >> i; ++i) {
			if (!(frame->targets & (1u << i)) || (SDL_GetWindowFlags(s->windows[i]) & SDL_WINDOW_MINIMIZED))
				continue;
			SDL_GPUTexture *image;
			if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, s->windows[i], &image, NULL, NULL)) {
				ok = false;
				continue;
			}
			targets[i] = image;
			execute |= image != NULL;
		}
	}
	/* SDL requires submission once any window supplied a texture. */
	if (!ok && !execute) {
		SDL_CancelGPUCommandBuffer(commands);
		return VRX_NOT_SUBMITTED;
	}
	if (execute && !vrx_t2_sdlgpu_replay(b, commands, targets, frame))
		ok = false;
	s->fences[frame->slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
	if (!s->fences[frame->slot])
		return execute ? VRX_UNFENCED : VRX_EMPTY_UNFENCED;
	if (!execute)
		return VRX_SKIPPED;
	return ok ? VRX_SUBMITTED : VRX_PARTIAL;
}

const vrx_backend_ops_t vrx_sdlgpu_ops = {
.error            = SDL_SetError,
.offscreen        = offscreen,
.create_slots     = create_slots,
.map              = map,
.unmap            = unmap,
.submit           = submit,
.wait             = wait_slot,
.idle             = idle,
.release_window   = release_window,
.initialize       = initialize_buffer,
.create_compute   = create_compute,
.destroy_compute  = destroy_compute,
.destroy_pipeline = destroy_pipeline,
.destroy_material = destroy_material,
.close            = close_device};

vrx_sdlgpu_state_t *vrx_sdlgpu_open(const vrx_sdlgpu_desc_t *d, bool managed)
{
	if (!d || !d->window || (!d->device && d->offscreen_target)) {
		SDL_SetError("VRX requires a window and a supplied device for borrowed targets");
		return NULL;
	}
	vrx_sdlgpu_state_t *s = calloc(1, sizeof(*s) + (managed ? sizeof(*s->tables) : 0));
	if (!s) {
		SDL_SetError("VRX SDL backend allocation failed");
		return NULL;
	}
	s->windows[0] = d->window;
	s->device     = d->device;
	s->owned      = !s->device;
	if (s->owned) {
		s->device = SDL_CreateGPUDevice(d->formats ? d->formats : SDL_GPU_SHADERFORMAT_SPIRV, d->debug, d->driver);
		if (!s->device || !SDL_ClaimWindowForGPUDevice(s->device, d->window)) {
			close_device(&s->base);
			return NULL;
		}
		s->claimed = true;
	}
	s->base.ops  = &vrx_sdlgpu_ops;
	s->base.caps = (vrx_capabilities_t){.presentation = true, .offscreen = true, .max_instances_per_draw = UINT32_MAX, .max_indirect_draws = 1};
	/* SDL Vulkan enables multi-draw when available and expands otherwise.
	 * The Vulkan minimum with multiDrawIndirect is 65535. */
	if ((s->owned || d->indirect_first_instance) && !strcmp(SDL_GetGPUDeviceDriver(s->device), "vulkan")) {
		s->base.caps.max_indirect_draws      = 65535;
		s->base.caps.indirect_first_instance = true;
	}
	/* SDL owns queue selection. Use Vulkan's guaranteed floor only when
	 * the backend accepts the common SPIR-V compute interface. */
	if (SDL_GetGPUShaderFormats(s->device) & SDL_GPU_SHADERFORMAT_SPIRV)
		s->base.caps.compute = (vrx_compute_limits_t){{65535, 65535, 65535}, {128, 128, 64}, 128, 128u << 20};
	s->base.device  = (vrx_device_t){.clock_ns = SDL_GetTicksNS, .context = &s->views, .pipeline = pipeline, .material = material, .pair = pair};
	s->base.buffers = (vrx_buffer_ops_t){s->device, create_buffer, destroy_buffer, create_color, NULL, destroy_color};
	return s;
}

bool vrx_sdlgpu_init(vrx_backend_t *b, SDL_GPUDevice *device, SDL_Window *window, const vrx_frame_limits_t *limits)
{
	if (!b || !device)
		return SDL_SetError("Invalid VRX backend or borrowed device");
	*b                    = (vrx_backend_t){0};
	vrx_sdlgpu_state_t *s = vrx_sdlgpu_open(&(vrx_sdlgpu_desc_t){.window = window, .device = device}, false);
	return s && vrx_backend_open(b, &s->base, limits, 0);
}

vrx_sdlgpu_views_t *vrx_sdlgpu_views(vrx_backend_t *b)
{
	if (b->state->ops != &vrx_sdlgpu_ops) {
		SDL_SetError("VRX backend does not use SDL GPU");
		return NULL;
	}
	return &((vrx_sdlgpu_state_t *)b->state)->views;
}

bool vrx_sdlgpu_backend_import_buffer(vrx_backend_t *b, SDL_GPUBuffer *buffer, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out)
{
	if (!vrx_sdlgpu_views(b))
		return false;
	return vrx_registry_import(b->resources, buffer, NULL, desc, out) || SDL_SetError("VRX buffer import failed");
}
