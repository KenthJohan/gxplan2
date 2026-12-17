#include "vrx_upload_times.h"
#include "../../../vendor/vrx/src/backend/sdlgpu/internal.h"
#include <SDL3/SDL_timer.h>
#ifdef VRX_BENCH_REPLAY
#include "vrx_direct_sdl.h"
replay_state_t replay_state;
bool           direct_sdl;
#endif

extern __typeof__(SDL_WaitForGPUFences)                      __real_SDL_WaitForGPUFences;
extern __typeof__(SDL_SubmitGPUCommandBufferAndAcquireFence) __real_SDL_SubmitGPUCommandBufferAndAcquireFence;
extern __typeof__(vrx_validate_commands)                     __real_vrx_validate_commands;
extern __typeof__(vrx_t2_sdlgpu_replay)                      __real_vrx_t2_sdlgpu_replay;

bool __wrap_SDL_WaitForGPUFences(SDL_GPUDevice *device, bool all, SDL_GPUFence *const *fences, Uint32 count)
{
	uint64_t start    = SDL_GetTicksNS();
	bool     ok       = __real_SDL_WaitForGPUFences(device, all, fences, count);
	upload_times.wait = SDL_GetTicksNS() - start;
	return ok;
}

SDL_GPUFence *__wrap_SDL_SubmitGPUCommandBufferAndAcquireFence(SDL_GPUCommandBuffer *cmd)
{
	uint64_t      start = SDL_GetTicksNS();
	SDL_GPUFence *fence = __real_SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	upload_times.submit = SDL_GetTicksNS() - start;
	return fence;
}

const char *__wrap_vrx_validate_commands(const vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list, vrx_validated_frame_t *frame)
{
	uint64_t    start     = SDL_GetTicksNS();
	const char *error     = __real_vrx_validate_commands(backend, list, frame);
	upload_times.validate = SDL_GetTicksNS() - start;
	return error;
}

bool __wrap_vrx_t2_sdlgpu_replay(const vrx_t2_sdlgpu_t *backend, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *target, const vrx_validated_frame_t *frame)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok =
#ifdef VRX_BENCH_REPLAY
	direct_sdl ? record_sdl(backend, cmd, target) :
#endif
	             __real_vrx_t2_sdlgpu_replay(backend, cmd, target, frame);
	upload_times.replay = SDL_GetTicksNS() - start;
	return ok;
}
