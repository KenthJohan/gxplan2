#pragma once
#include "../../resources/bindings.h"
#include "vrx/vrx_t2_sdlgpu.h"
#include "../../vrx_t2.h"
#include "../../resources/registry.h"
struct vrx_sdlgpu_state {
	vrx_bindings_t        *bindings;
	SDL_GPUDevice         *device;
	SDL_Window            *window;
	SDL_GPUTransferBuffer *transfers[VRX_FRAMES_IN_FLIGHT];
	SDL_GPUFence          *fences[VRX_FRAMES_IN_FLIGHT];
	uint32_t               slot;
	bool                   submission_failed;
	uint64_t               frame_start_ns;
};

/* Private trust boundary between full validation and unchecked dispatch. */
typedef struct {
	const vrx_t2cmd_list_t *list;
	uint32_t                slot;
} vrx_validated_frame_t;

const char *vrx_validate_commands(const vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list,
vrx_validated_frame_t *validated);
bool        vrx_t2_sdlgpu_replay(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *commands,
       SDL_GPUTexture *swapchain, const vrx_validated_frame_t *frame);

#ifdef VRX_BENCH_VALIDATION
enum { UPLOAD_COST,
	PASS_COST,
	BIND_COST,
	DRAW_COST,
	COST_COUNT };
typedef struct {
	uint64_t ns[COST_COUNT];
	unsigned count[COST_COUNT];
} vrx_validation_cost_t;
extern vrx_validation_cost_t vrx_validation_cost;
#endif
