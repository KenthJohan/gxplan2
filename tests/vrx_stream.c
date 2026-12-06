#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>

int main(void)
{
	vrx_stream_t stream;
	vrx_stream_init(&stream, 2, 8, 1024);
	vrx_gcmd_mesh_t mesh   = {.index_count = 3};
	uint64_t        keys[] = {
    VRX_KEY_MAKE(255, 65535, 65535, 0),
    VRX_KEY_MAKE(0, 0, 0, 5),
    VRX_KEY_MAKE(1, 0, 0, 0),
    VRX_KEY_MAKE(0, 0, 0, 5),
    };
	vrx_stream_submit_mesh(&stream, 0, keys[0], &mesh);
	vrx_stream_submit_mesh(&stream, 0, keys[1], &mesh);
	vrx_stream_submit_mesh(&stream, 1, keys[2], &mesh);
	vrx_stream_submit_mesh(&stream, 1, keys[3], &mesh);
	vrx_stream_rsort(&stream);
	assert(stream.sorted_count == 4);
	assert(stream.sorted[0].key == keys[1]);
	assert(stream.sorted[0].thread_id == 0);
	assert(stream.sorted[1].key == keys[3]);
	assert(stream.sorted[1].thread_id == 1);
	assert(stream.sorted[2].key == keys[2]);
	assert(stream.sorted[3].key == keys[0]);
	assert(((vrx_gcmd_mesh_t *)vrx_stream_payload(&stream, stream.sorted[0]))->index_count == 3);

	vrx_backend_sdlgpu_t backend;
	vrx_backend_sdlgpu_init(&backend, NULL, NULL);
	assert(!vrx_backend_sdlgpu_execute(&backend, &stream));
	assert(SDL_strstr(SDL_GetError(), "Invalid VRX") != NULL);
	vrx_stream_clear(&stream);
	vrx_gcmd_particles_t particles = {0};
	vrx_stream_submit_particles(&stream, 0, 0, &particles);
	assert(!vrx_backend_sdlgpu_execute(&backend, &stream));
	assert(SDL_strstr(SDL_GetError(), "Unsupported VRX") != NULL);
	vrx_stream_clear(&stream);
	vrx_stream_rsort(&stream);
	assert(stream.sorted_count == 0);
	vrx_backend_sdlgpu_fini(&backend);
	vrx_stream_fini(&stream);
	return 0;
}
