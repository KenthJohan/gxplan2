#include <SDL3/SDL.h>
#include <vrx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "triangle_vert.h"
#include "triangle_frag.h"
#include "particles_vert.h"

typedef enum {
	RENDER_PASS_OPAQUE      = 0,
	RENDER_PASS_TRANSPARENT = 1,
} render_pass_t;

typedef struct {
	float position[2];
	float color[3];
} vertex_t;

typedef struct {
	float position[2];
	float color[3];
} ParticleVertex;

void mat4_identity(float mat[16])
{
	for (int i = 0; i < 16; i++)
		mat[i] = (i % 5 == 0) ? 1.0f : 0.0f;
}

void submit_static_triangle(vrx_stream_t *stream, vrx_gring_allocator_t *ring, uint16_t tid)
{
	uint32_t num_verts    = 3;
	uint32_t bytes_needed = num_verts * sizeof(vertex_t);

	// 1. Lock-free bump allocation from the GPU ring buffer
	vrx_gring_slice_t v_slice = vrx_gring_alloc(ring, bytes_needed, alignof(vertex_t));

	// 2. Write vertices directly into mapped GPU/staging memory
	vertex_t *verts = (vertex_t *)v_slice.cpu_ptr;
	// Fill in the vertex data for the static triangle
	verts[0] = (vertex_t){{0.0f, -0.65f}, {1.0f, 0.25f, 0.2f}};
	verts[1] = (vertex_t){{0.65f, 0.55f}, {0.2f, 0.85f, 0.45f}};
	verts[2] = (vertex_t){{-0.65f, 0.55f}, {0.25f, 0.45f, 1.0f}};

	// 3. Submit Tier 1 draw command referencing the ring offset
	vrx_gcmd_indexed_t cmd = {
	.vbo_handle         = v_slice.buffer_handle, // Dynamic vertex buffer from ring
	.ibo_handle         = VRX_INVALID_HANDLE,
	.vertex_byte_offset = v_slice.byte_offset, // Offset inside the ring buffer
	.index_byte_offset  = 0,
	.count              = num_verts,
	.instance_count     = 1,
	};
	mat4_identity(cmd.model_matrix);

	uint64_t key = VRX_KEY_MAKE(RENDER_PASS_OPAQUE, /*pipe=*/1, /*mat=*/5, /*depth=*/300);
	cmd_stream_push(stream, tid, key, VRX_GCMD_TAG_INDEXED, &cmd, sizeof(cmd), alignof(vrx_gcmd_indexed_t));
}

void submit_dynamic_particles(vrx_stream_t *stream, vrx_gring_allocator_t *ring, uint16_t tid, uint32_t quad_count)
{
	// 1. Allocate dynamic vertex data from the ring buffer (handle = 0)
	uint32_t          vert_bytes = quad_count * 4 * sizeof(ParticleVertex);
	vrx_gring_slice_t v_slice    = vrx_gring_alloc(ring, vert_bytes, 16);
	fill_particle_vertices((ParticleVertex *)v_slice.cpu_ptr, quad_count);

	// 2. Emit the exact same DrawIndexedCmd!
	// (Pro tip: reuse a single static quad Index Buffer `ibo_handle = 1` instead of uploading indices!)
	vrx_gcmd_indexed_t cmd = {
	.vbo_handle         = v_slice.buffer_handle, // 0 (Giant Ring Buffer)
	.ibo_handle         = 1,                     // Static pre-filled [0,1,2, 2,1,3, ...] index buffer
	.vertex_byte_offset = v_slice.byte_offset,   // Dynamic offset inside ring buffer
	.index_byte_offset  = 0,
	.index_count        = quad_count * 6,
	.instance_count     = 1,
	};
	mat4_identity(cmd.model_matrix);

	uint64_t key = VRX_KEY_MAKE(RENDER_PASS_TRANSPARENT, /*pipe=*/3, /*mat=*/20, /*depth=*/450);
	cmd_stream_push(stream, tid, key, VRX_GCMD_TAG_INDEXED, &cmd, sizeof(cmd), alignof(vrx_gcmd_indexed_t));
}



int main(int argc, char **argv)
{
	int                      frame_limit  = argc == 3 && strcmp(argv[1], "--frames") == 0 ? atoi(argv[2]) : 0;
	int                      result       = 1;
	SDL_Window              *window       = NULL;
	SDL_GPUDevice           *device       = NULL;
	SDL_GPUGraphicsPipeline *pipelines[2] = {NULL};
	bool                     claimed      = false;
	vrx_gring_allocator_t ring;

	vrx_gring_allocator_init(&ring, 4096);

	if (!SDL_Init(SDL_INIT_VIDEO))
		goto cleanup;
	window = SDL_CreateWindow("VRX particles", 800, 600, SDL_WINDOW_RESIZABLE);
	if (!window)
		goto cleanup;
	device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, NULL);
	if (!device)
		goto cleanup;
	if (!SDL_ClaimWindowForGPUDevice(device, window))
		goto cleanup;
	claimed = true;


	vrx_backend_sdlgpu_t backend;
	vrx_backend_sdlgpu_init(&backend, device, window);
	vrx_sdlgpu_material_t material = {0};
	backend.pipelines              = pipelines;
	backend.pipeline_count         = 2;
	backend.materials              = &material;
	backend.material_count         = 1;
	vrx_stream_t stream;
	vrx_stream_init(&stream, 1, 64, 4096);
	result       = 0;
	bool running = true;
	int  frames  = 0;
	while (running) {
		vrx_gring_begin(&ring, frames);
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
				running = false;
		}
		if (!running)
			break;

		submit_static_triangle(&stream, &ring, 0);

		if (!vrx_backend_sdlgpu_execute(&backend, &stream)) {
			result = 1;
			break;
		}
		vrx_stream_clear(&stream);
		if (frame_limit > 0 && ++frames >= frame_limit)
			break;
	}
	vrx_stream_fini(&stream);
	vrx_backend_sdlgpu_fini(&backend);

cleanup:
	if (result)
		fprintf(stderr, "VRX demo failed: %s\n", SDL_GetError());
	if (device) {
		SDL_WaitForGPUIdle(device);
		vrx_gring_allocator_fini(&ring);
		for (size_t i = 0; i < SDL_arraysize(pipelines); ++i) {
			if (pipelines[i])
				SDL_ReleaseGPUGraphicsPipeline(device, pipelines[i]);
		}
		if (claimed)
			SDL_ReleaseWindowFromGPUDevice(device, window);
		SDL_DestroyGPUDevice(device);
	}
	if (window)
		SDL_DestroyWindow(window);
	SDL_Quit();
	return result;
}
