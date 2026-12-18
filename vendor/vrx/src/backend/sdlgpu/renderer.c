#include "vrx/vrx_renderer.h"
#include "internal.h"
#include "../../recording/packet.h"
#include <stdlib.h>
#include <string.h>

struct vrx_renderer {
	vrx_frame_t              frame;
	vrx_t2cmd_list_t         commands;
	vrx_t2_sdlgpu_t          backend;
	vrx_compile_mode_t       mode;
	const vrx_executor_t    *executor;
	SDL_GPUDevice           *device;
	SDL_Window              *window;
	bool                     owned, claimed;
	vrx_bindings_t           bindings;
	SDL_GPUGraphicsPipeline *pipelines[VRX_BINDING_SLOTS];
	vrx_sdlgpu_material_t    materials[VRX_BINDING_SLOTS];
	/* An unsuccessful setup submission needs idle before reclamation. */
	SDL_GPUTransferBuffer *pending_upload;
	SDL_GPUFence          *pending_fence;
};

static void destroy_pipeline(void *device, void *pipeline)
{
	SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
}

static void destroy_material(void *context, void *pairs)
{
	(void)context;
	free(pairs);
}

bool vrx_renderer_destroy(vrx_renderer_t *r)
{
	if (!r)
		return true;
	if (r->pending_upload) {
		if (!SDL_WaitForGPUIdle(r->device))
			return false;
		if (r->pending_fence)
			SDL_ReleaseGPUFence(r->device, r->pending_fence);
		SDL_ReleaseGPUTransferBuffer(r->device, r->pending_upload);
		r->pending_upload = NULL;
	}
	if (!vrx_t2_sdlgpu_fini(&r->backend))
		return false;
	vrx_frame_fini(&r->frame);
	vrx_t2cmd_list_free(&r->commands);
	vrx_pool_fini(&r->bindings.materials);
	vrx_pool_fini(&r->bindings.pipelines);
	if (r->claimed)
		SDL_ReleaseWindowFromGPUDevice(r->device, r->window);
	if (r->owned && r->device)
		SDL_DestroyGPUDevice(r->device);
	free(r);
	return true;
}

vrx_renderer_t *vrx_renderer_create(const vrx_renderer_desc_t *d)
{
	if (!d || !d->window || (!d->device && d->offscreen_target) ||
	    (d->mode != VRX_COMPILE_OPTIMIZED && d->mode != VRX_COMPILE_REFERENCE) ||
	    (d->executor && (!d->executor->workers || !d->executor->dispatch))) {
		SDL_SetError("Invalid VRX renderer configuration");
		return NULL;
	}
	vrx_renderer_t *r = calloc(1, sizeof(*r));
	if (!r) {
		SDL_SetError("VRX renderer allocation failed");
		return NULL;
	}
	vrx_t2cmd_list_init(&r->commands);
	r->mode     = d->mode;
	r->executor = d->executor;
	r->window   = d->window;
	r->device   = d->device;
	r->owned    = !d->device;
	if (r->owned) {
		r->device = SDL_CreateGPUDevice(d->formats ? d->formats : SDL_GPU_SHADERFORMAT_SPIRV, d->debug, d->driver);
		if (!r->device || !SDL_ClaimWindowForGPUDevice(r->device, r->window))
			goto fail;
		r->claimed = true;
	}
	vrx_frame_limits_t limits = d->limits;
	if (!limits.staging_bytes)
		limits.staging_bytes = 2048 * 1024;
	if (!limits.vertex_bytes)
		limits.vertex_bytes = 512 * 1024;
	if (!limits.index_bytes)
		limits.index_bytes = 256 * 1024;
	if (!limits.storage_bytes)
		limits.storage_bytes = 1280 * 1024;
	if (!limits.max_uploads)
		limits.max_uploads = 8192;
	vrx_encoder_desc_t enc = d->encoders;
	if (!enc.workers)
		enc.workers = 1;
	if (!enc.draws)
		enc.draws = 4096;
	if (!enc.payload_bytes)
		enc.payload_bytes = 512 * 1024;
	if (!vrx_frame_init(&r->frame, &enc)) {
		SDL_SetError("Invalid or unavailable VRX worker, packet or payload budget");
		goto fail;
	}
	vrx_t2_sdlgpu_t *b = &r->backend;
	if (!vrx_t2_sdlgpu_init(b, r->device, r->window, &limits))
		goto fail;
	vrx_pool_init(&r->bindings.pipelines, destroy_pipeline, r->device);
	vrx_pool_init(&r->bindings.materials, destroy_material, NULL);
	r->frame.recording->bindings = b->state->bindings = &r->bindings;
	b->pipelines                                      = r->pipelines;
	b->materials                                      = r->materials;
	b->pipeline_count = b->material_count = VRX_BINDING_SLOTS;
	b->offscreen_target                   = d->offscreen_target;
	if (d->max_instances_per_draw)
		b->max_instances_per_draw = d->max_instances_per_draw;
	return r;
fail:
	vrx_renderer_destroy(r);
	return NULL;
}

SDL_GPUDevice *vrx_renderer_device(vrx_renderer_t *r)
{
	return r->device;
}

bool vrx_renderer_pipeline(vrx_renderer_t *r, const SDL_GPUGraphicsPipelineCreateInfo *info, vrx_pipeline_handle_t *out)
{
	if (!info || !out)
		return SDL_SetError("Invalid VRX pipeline arguments");
	SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(r->device, info);
	if (!p)
		return false;
	uint64_t id = vrx_pool_register(&r->bindings.pipelines, p);
	if (!id) {
		SDL_ReleaseGPUGraphicsPipeline(r->device, p);
		return SDL_SetError("VRX pipeline allocation failed (%d slots)", VRX_BINDING_SLOTS);
	}
	r->pipelines[vrx_binding_slot(id)] = p;
	out->id                            = id;
	return true;
}

bool vrx_renderer_material(vrx_renderer_t *r, const vrx_sdlgpu_material_t *desc, vrx_material_handle_t *out)
{
	if (!desc || !out || (desc->fragment_sampler_count && !desc->fragment_samplers))
		return SDL_SetError("Invalid VRX material arguments");
	uint32_t                      n     = desc->fragment_sampler_count;
	SDL_GPUTextureSamplerBinding *pairs = NULL;
	if (n) {
		pairs = calloc(n, sizeof(*pairs));
		if (!pairs)
			return SDL_SetError("VRX material allocation failed");
		for (uint32_t i = 0; i < n; i++) {
			pairs[i] = desc->fragment_samplers[i];
			if (!pairs[i].texture || !pairs[i].sampler) {
				free(pairs);
				return SDL_SetError("Missing VRX texture or sampler");
			}
		}
	}
	uint64_t id = vrx_pool_register(&r->bindings.materials, pairs);
	if (!id) {
		free(pairs);
		return SDL_SetError("VRX material allocation failed (%d slots)", VRX_BINDING_SLOTS);
	}
	r->materials[vrx_binding_slot(id)] = (vrx_sdlgpu_material_t){pairs, n};
	out->id                            = id;
	return true;
}

bool vrx_renderer_release_pipeline(vrx_renderer_t *r, vrx_pipeline_handle_t h)
{
	return vrx_pool_release(&r->bindings.pipelines, h.id);
}

bool vrx_renderer_release_material(vrx_renderer_t *r, vrx_material_handle_t h)
{
	return vrx_pool_release(&r->bindings.materials, h.id);
}

bool vrx_renderer_release_buffer(vrx_renderer_t *r, vrx_buffer_handle_t h)
{
	return vrx_buffer_release(r->backend.resources, h);
}

bool vrx_renderer_import_buffer(vrx_renderer_t *r, SDL_GPUBuffer *native, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out)
{
	return vrx_t2_sdlgpu_import_buffer(&r->backend, native, desc, out);
}

static bool initialize_buffer(vrx_renderer_t *r, SDL_GPUBuffer *dst, const void *data, uint32_t bytes)
{
	SDL_GPUDevice         *device = r->device;
	uint32_t               size   = vrx_transfer_bytes(bytes);
	SDL_GPUTransferBuffer *src    = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.size = size, .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD});
	if (!src)
		return false;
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
		return false;
	}
	SDL_ReleaseGPUFence(device, fence);
	SDL_ReleaseGPUTransferBuffer(device, src);
	return true;
fail:
	SDL_ReleaseGPUTransferBuffer(device, src);
	return false;
}

bool vrx_renderer_buffer(vrx_renderer_t *r, const vrx_buffer_desc_t *desc, const void *data, vrx_buffer_handle_t *out)
{
	vrx_resources_t *resources = r->backend.resources;
	if (!out || !desc || r->backend.ring.mapped_base || r->pending_upload || r->backend.state->submission_failed ||
	    (data && (desc->memory != VRX_MEMORY_GPU || desc->byte_size > UINT32_MAX - 3)))
		return SDL_SetError("Invalid VRX persistent buffer or setup state");
	vrx_buffer_handle_t h;
	if (!vrx_buffer_create(resources, desc, &h))
		return SDL_SetError("VRX buffer creation failed (%d persistent slots, check usage and size)", VRX_BUFFER_SLOTS - VRX_FRAME_ARENAS);
	if (data && !initialize_buffer(r, vrx_registry_native(resources, h), data, desc->byte_size)) {
		if (!r->pending_upload)
			vrx_buffer_release(resources, h);
		return false;
	}
	*out = h;
	return true;
}

bool vrx_renderer_begin(vrx_renderer_t *r, const vrx_frame_desc_t *desc)
{
	vrx_t2_sdlgpu_t *b = &r->backend;
	if (r->pending_upload)
		return SDL_SetError("VRX setup upload failed, destroy renderer");
	if (!vrx_t2_sdlgpu_begin(b))
		return false;
	vrx_t2cmd_list_clear(&r->commands);
	if (!vrx_frame_begin(&r->frame, b->resources, &b->transforms, desc)) {
		vrx_t2_sdlgpu_cancel(b);
		return SDL_SetError("VRX pass declaration or allocation failed");
	}
	return true;
}

vrx_encoder_t vrx_renderer_encoder(vrx_renderer_t *r, size_t worker)
{
	return vrx_frame_encoder(&r->frame, worker);
}

bool vrx_renderer_alloc(vrx_renderer_t *r, vrx_buffer_usage_t usage, uint32_t bytes, uint32_t alignment, vrx_gring_slice_t *out)
{
	return vrx_gring_alloc(&r->backend.ring, usage, bytes, alignment, out) ||
	       SDL_SetError("VRX reservation failed for %u bytes (check recording, alignment, staging, destination and upload budgets)", bytes);
}

bool vrx_renderer_transforms(vrx_renderer_t *r, uint32_t count, vrx_gring_slice_t *out)
{
	return vrx_transforms_alloc(&r->backend.transforms, count, out) ||
	       SDL_SetError("VRX reservation failed for %u matrices (check recording, storage, staging and upload budgets)", count);
}

bool vrx_renderer_compile(vrx_renderer_t *r)
{
	bool ok = r->executor ? vrx_frame_compile_parallel(&r->frame, &r->commands, r->mode, r->executor) :
	                        vrx_frame_compile(&r->frame, &r->commands, r->mode);
	return ok || SDL_SetError("VRX compilation failed (check draws, executor, storage, staging and upload budgets)");
}

bool vrx_renderer_submit(vrx_renderer_t *r)
{
	return vrx_t2_sdlgpu_submit(&r->backend, &r->commands);
}

bool vrx_renderer_cancel(vrx_renderer_t *r)
{
	return vrx_t2_sdlgpu_cancel(&r->backend);
}

bool vrx_renderer_end(vrx_renderer_t *r)
{
	if (vrx_renderer_compile(r) && vrx_renderer_submit(r))
		return true;
	if (r->backend.ring.mapped_base)
		vrx_renderer_cancel(r);
	return false;
}

vrx_renderer_stats_t vrx_renderer_stats(vrx_renderer_t *r)
{
	return (vrx_renderer_stats_t){r->commands.stats, r->commands.head, r->backend.cpu_frame_ns};
}
