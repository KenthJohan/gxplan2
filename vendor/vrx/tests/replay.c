#include "replay.h"

int main(void)
{
	for (size_t i = 0; i < SDL_arraysize(scenes); ++i) {
		const scene_t *scene = &scenes[i];
		replay_t       ctx   = {0};
		replay_init(&ctx, scene);
		const vrx_compile_mode_t modes[] = {VRX_COMPILE_REFERENCE, VRX_COMPILE_OPTIMIZED};
		for (size_t j = 0; j < SDL_arraysize(modes); ++j) {
			pool_t pool       = {0};
			bool   persistent = modes[j] == VRX_COMPILE_OPTIMIZED;
			if (persistent)
				pool_init(&pool.pool, scene->workers);
			assert(vrx_t2_sdlgpu_begin(&ctx.backend));
			assert(vrx_frame_begin(&ctx.frame, ctx.backend.resources, &ctx.backend.transforms, &ctx.desc));
			targets_t targets = produce(scene, &ctx.frame, &ctx.backend.transforms, ctx.buffers, &pool, persistent);
			if (persistent)
				pool_fini(&pool.pool);
			assert(vrx_frame_compile(&ctx.frame, &ctx.list, modes[j]));
			verify(scene, &ctx.list, ctx.order, ctx.expected, ctx.storage, modes[j] == VRX_COMPILE_REFERENCE, ctx.buffers, targets);
			assert(vrx_t2_sdlgpu_cancel(&ctx.backend));
		}
		replay_fini(&ctx);
	}
	return 0;
}
