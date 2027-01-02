/* One coordinator. Keep clocks outside command loops. */
#include "scene.h"
#include "../../vendor/vrx/src/rendering/backend/sdlgpu/internal.h"
#include "../../vendor/vrx/src/rendering/backend/vulkan/internal.h"

Observation *measuring;

extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
extern __typeof__(vkx_replay)            __real_vkx_replay;
extern __typeof__(vrx_t2_sdlgpu_replay)  __real_vrx_t2_sdlgpu_replay;

#ifdef VRX_BENCH_ADDRESSING
extern __typeof__(vkx_replay)            vkx_first_index_replay;
extern __typeof__(vrx_t2_sdlgpu_replay)  vrx_first_index_sdlgpu_replay;
static __typeof__(vkx_replay)           *replay_vk;
static __typeof__(vrx_t2_sdlgpu_replay) *replay_sdl;

void select_replay(Addressing addressing)
{
	REQUIRE(addressing == SLICES || addressing == FIRST_INDEX);
	replay_vk  = addressing == SLICES ? __real_vkx_replay : vkx_first_index_replay;
	replay_sdl = addressing == SLICES ? __real_vrx_t2_sdlgpu_replay : vrx_first_index_sdlgpu_replay;
}
#else
#define replay_vk  __real_vkx_replay
#define replay_sdl __real_vrx_t2_sdlgpu_replay
#endif

const char *__wrap_vrx_validate_commands(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, vrx_validated_frame_t *frame)
{
	uint64_t    start   = SDL_GetTicksNS();
	const char *error   = __real_vrx_validate_commands(b, list, frame);
	measuring->validate = SDL_GetTicksNS() - start;
	return error;
}

bool __wrap_vkx_replay(const vrx_backend_t *b, const vrx_validated_frame_t *frame, const vkx_image_t *target)
{
	uint64_t start              = SDL_GetTicksNS();
	bool     ok                 = replay_vk(b, frame, target);
	measuring->replay           = SDL_GetTicksNS() - start;
	const vkx_slot_t *slot      = &((vkx_t *)b->state)->slots[frame->slot];
	measuring->uploads          = slot->uploads;
	const vkx_buffer_t *storage = vrx_registry_frame(b->resources, VRX_FRAME_STORAGE);
	measuring->storage_flags    = buffer_flags(storage->handle);
	measuring->staging_flags    = buffer_flags(slot->staging.handle);
	return ok;
}

bool __wrap_vrx_t2_sdlgpu_replay(const vrx_backend_t *b, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *const *target, const vrx_validated_frame_t *frame)
{
	uint64_t start    = SDL_GetTicksNS();
	bool     ok       = replay_sdl(b, cmd, target, frame);
	measuring->replay = SDL_GetTicksNS() - start;
	return ok;
}

extern __typeof__(SDL_WaitForGPUFences) __real_SDL_WaitForGPUFences;
extern __typeof__(vkWaitForFences)      __real_vkWaitForFences;
bool                                    __wrap_SDL_WaitForGPUFences(SDL_GPUDevice *device, bool all, SDL_GPUFence *const *fences, Uint32 count)
{
	uint64_t start = SDL_GetTicksNS();
	bool     ok    = __real_SDL_WaitForGPUFences(device, all, fences, count);
	if (measuring)
		measuring->wait += SDL_GetTicksNS() - start;
	return ok;
}
VkResult __wrap_vkWaitForFences(VkDevice device, uint32_t count, const VkFence *fences, VkBool32 all, uint64_t timeout)
{
	uint64_t start  = SDL_GetTicksNS();
	VkResult result = __real_vkWaitForFences(device, count, fences, all, timeout);
	if (measuring)
		measuring->wait += SDL_GetTicksNS() - start;
	return result;
}
