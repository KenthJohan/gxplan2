#include "internal.h"
#include <stdlib.h>

vrx_renderer_t *vrx_sdlgpu_create(const vrx_sdlgpu_desc_t *desc)
{
	vrx_sdlgpu_state_t *m = vrx_sdlgpu_open(desc, true);
	if (!m)
		return NULL;
	m->views = (vrx_sdlgpu_views_t){m->tables->pipelines, VRX_BINDING_SLOTS, m->tables->materials, VRX_BINDING_SLOTS, desc->offscreen_target};
	if (!desc->offscreen_target)
		m->format = SDL_GetGPUSwapchainTextureFormat(m->device, desc->window);
	return vrx_renderer_open(&m->base, &desc->renderer);
}

static vrx_sdlgpu_state_t *managed(vrx_renderer_t *r)
{
	if (r->backend.state->ops != &vrx_sdlgpu_ops) {
		SDL_SetError("VRX renderer does not use SDL GPU");
		return NULL;
	}
	return (vrx_sdlgpu_state_t *)r->backend.state;
}

bool vrx_sdlgpu_register_window(vrx_renderer_t *r, SDL_Window *window, vrx_target_handle_t *out)
{
	vrx_sdlgpu_state_t *s = managed(r);
	if (!s)
		return false;
	if (!window)
		return SDL_SetError("Missing VRX SDL window");
	for (unsigned i = 0; i < VRX_MAX_WINDOW_TARGETS; ++i)
		if (s->windows[i] == window)
			return SDL_SetError("VRX window already registered");
	vrx_target_handle_t h = vrx_window_identity(r, out);
	if (!h.id || !SDL_ClaimWindowForGPUDevice(s->device, window))
		return false;
	if (SDL_GetGPUSwapchainTextureFormat(s->device, window) != s->format) {
		SDL_ReleaseWindowFromGPUDevice(s->device, window);
		return SDL_SetError("Incompatible VRX swapchain format");
	}
	unsigned i             = vrx_binding_slot(h.id);
	s->windows[i]          = window;
	r->bindings.windows[i] = *out = h;
	return true;
}

SDL_GPUDevice *vrx_sdlgpu_device(vrx_renderer_t *r)
{
	vrx_sdlgpu_state_t *m = managed(r);
	return m ? m->device : NULL;
}

bool vrx_sdlgpu_pipeline(vrx_renderer_t *r, const SDL_GPUGraphicsPipelineCreateInfo *info, vrx_layout_t instances, vrx_pipeline_handle_t *out)
{
	vrx_sdlgpu_state_t *m = managed(r);
	if (!m)
		return false;
	if (!info || !out || !vrx_pipeline_layout(instances))
		return SDL_SetError("Invalid VRX pipeline arguments");
	SDL_GPUGraphicsPipeline *p = SDL_CreateGPUGraphicsPipeline(m->device, info);
	if (!p)
		return false;
	uint64_t id = vrx_pool_register(&r->bindings.pipelines, p, NULL);
	if (!id) {
		SDL_ReleaseGPUGraphicsPipeline(m->device, p);
		return SDL_SetError("VRX pipeline allocation failed (%d slots)", VRX_BINDING_SLOTS);
	}
	m->tables->pipelines[vrx_binding_slot(id)] = (vrx_sdlgpu_pipeline_t){p, instances};
	out->id                                    = id;
	return true;
}

bool vrx_sdlgpu_material(vrx_renderer_t *r, const vrx_sdlgpu_material_t *desc, vrx_material_handle_t *out)
{
	vrx_sdlgpu_state_t *m = managed(r);
	if (!m)
		return false;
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
	vrx_material_views_t copied = {desc->views, n};
	uint64_t             id     = vrx_pool_register(&r->bindings.materials, pairs, &copied);
	if (!id) {
		free(pairs);
		return SDL_SetError("Invalid VRX texture views or unavailable material allocation (%d slots)", VRX_BINDING_SLOTS);
	}
	m->tables->materials[vrx_binding_slot(id)] = (vrx_sdlgpu_material_t){.fragment_samplers = pairs, .fragment_sampler_count = n, .views = copied.views};
	out->id                                    = id;
	return true;
}

bool vrx_sdlgpu_import_buffer(vrx_renderer_t *r, SDL_GPUBuffer *native, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out)
{
	return vrx_sdlgpu_backend_import_buffer(&r->backend, native, desc, out);
}
