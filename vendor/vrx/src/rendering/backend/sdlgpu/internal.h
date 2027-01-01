#pragma once
#include "../internal.h"
#include "vrx/vrx_sdlgpu.h"

typedef struct {
	vrx_sdlgpu_pipeline_t pipelines[VRX_BINDING_SLOTS];
	vrx_sdlgpu_material_t materials[VRX_BINDING_SLOTS];
} vrx_sdlgpu_tables_t;

typedef struct {
	vrx_backend_state_t    base;
	SDL_GPUDevice         *device;
	SDL_Window            *windows[VRX_MAX_WINDOW_TARGETS];
	SDL_GPUTextureFormat   format;
	bool                   owned, claimed;
	vrx_sdlgpu_views_t     views;
	SDL_GPUTransferBuffer *transfers[VRX_FRAMES_IN_FLIGHT];
	SDL_GPUFence          *fences[VRX_FRAMES_IN_FLIGHT];
	SDL_GPUTransferBuffer *pending_upload;
	SDL_GPUFence          *pending_fence;
	/* One set for managed registration. Explicit callers supply their own. */
	vrx_sdlgpu_tables_t tables[];
} vrx_sdlgpu_state_t;

extern const vrx_backend_ops_t vrx_sdlgpu_ops;
vrx_sdlgpu_state_t            *vrx_sdlgpu_open(const vrx_sdlgpu_desc_t *desc, bool managed);
bool                           vrx_t2_sdlgpu_replay(const vrx_backend_t *backend, SDL_GPUCommandBuffer *commands,
                          SDL_GPUTexture *const *targets, const vrx_validated_frame_t *frame);
