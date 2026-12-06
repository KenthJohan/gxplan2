#include <stdint.h>

#include <vrx.h>

int main(int argc, char **argv)
{
	// Suppress unused parameter warnings
	(void)argc;
	(void)argv;

	vrx_stream_t stream;
	vrx_stream_init(&stream, 2, 1024, 64 * 1024);

	vrx_backend_sdlgpu_t backend;
	vrx_backend_sdlgpu_init(&backend);

	// --- FRAME LOOP ---
	while (true) {
		// Phase 1: Parallel Tier 1 recording (threads run concurrently, zero locks)
		worker_thread_0_cull_scene(&stream);
		worker_thread_1_cull_vfx(&stream);

		// Phase 2: Sort 16-byte keys & compile into minimal Tier 2 RHI commands
		vrx_backend_sdlgpu_execute(&backend, &stream);

		// Phase 3: Reset bump arenas in O(1) time for next frame
		vrx_stream_clear(&stream);
        break;
	}

	vrx_backend_sdlgpu_fini(&backend);
	return 0;
}
