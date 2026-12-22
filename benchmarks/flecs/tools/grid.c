#include "../../support/gpu/vrx_gpu_assets.h"
#include <inttypes.h>

/* 90b8b33, before grid_matrix was factored out. Keep allocation out
 * of both fused loops. Use the same grid and compare every byte. */
static void original(grid_t grid, const vrx_gring_slice_t *v, const vrx_gring_slice_t *i, const vrx_gring_slice_t *m)
{
	for (unsigned j = 0; j < grid.cols * grid.rows; j++) {
		float    c          = shade(j) / 255.f;
		vertex_t triangle[] = {{{0, -.8f}, {c, 0, c}}, {{.8f, .8f}, {c, 0, c}}, {{-.8f, .8f}, {c, 0, c}}};
		unsigned x = center(j % grid.cols, grid.cols, WIDTH), y = center(j / grid.cols, grid.rows, HEIGHT);
		float    matrix[16] = {[0] = 1.f / grid.cols, [5] = 1.f / grid.rows, [10] = 1, [15] = 1, [12] = (2.f * x + 1) / WIDTH - 1, [13] = 1 - (2.f * y + 1) / HEIGHT};
		memcpy((vertex_t *)v->cpu_ptr + 3 * j, triangle, sizeof(triangle));
		memcpy((uint16_t *)i->cpu_ptr + 3 * j, (uint16_t[]){0, 1, 2}, 6);
		memcpy((float *)m->cpu_ptr + 16 * j, matrix, sizeof(matrix));
	}
}

int main(void)
{
	CHECK(SDL_Init(SDL_INIT_VIDEO));
	SDL_Window    *window = SDL_CreateWindow("Grid", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	SDL_GPUDevice *device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
	CHECK(device && window && SDL_ClaimWindowForGPUDevice(device, window));
	vrx_backend_t b;
	CHECK(vrx_sdlgpu_init(&b, device, window, &(vrx_frame_limits_t){15 << 20, 6 << 20, 1 << 20, 8 << 20, 100003}));
	enum { N = 100000 };
	grid_t               grid = {400, 250};
	static unsigned char expected[N * 130], scratch[N * 130];
	vrx_gring_slice_t    golden[] = {{.cpu_ptr = expected}, {.cpu_ptr = expected + N * 60}, {.cpu_ptr = expected + N * 66}};
	original(grid, golden, golden + 1, golden + 2);
	const char *names[] = {"old_host", "new_host", "old_mapped", "new_mapped", "copy_mapped", "matrix_host", "matrix_mapped"};
	puts("run,sample,mode,ns");
	for (int run = 1; run <= 2; run++) {
		for (int trial = -1; trial < 101; trial++) {
			for (int k = 0; k < 7; k++) {
				int mode = (trial + 7 + (run == 1 ? k : 6 - k)) % 7;
				CHECK(vrx_backend_begin(&b));
				vrx_gring_slice_t chunks[3];
				CHECK(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, N, {0, 60, 4}}, chunks));
				CHECK(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, N, {0, 6, 4}}, chunks + 1));
				CHECK(vrx_gring_alloc(&b.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, N, {1, 64, 64}}, chunks + 2));
				if (mode < 2 || mode == 5) {
					chunks[0].cpu_ptr = scratch;
					chunks[1].cpu_ptr = scratch + N * 60;
					chunks[2].cpu_ptr = scratch + N * 66;
				}
				uint64_t start = SDL_GetTicksNS();
				switch (mode) {
				case 0:
				case 2:
					original(grid, chunks, chunks + 1, chunks + 2);
					break;
				case 1:
				case 3:
					fill_grid(grid, chunks, chunks + 1, chunks + 2);
					break;
				case 4:
					for (unsigned j = 0; j < 3; j++)
						memcpy(chunks[j].cpu_ptr, golden[j].cpu_ptr, chunks[j].destination.byte_size);
					break;
				default:
					for (unsigned j = 0; j < N; j++)
						grid_matrix((float *)chunks[2].cpu_ptr + 16 * j, grid, j, 0);
				}
				uint64_t elapsed = SDL_GetTicksNS() - start;
				for (unsigned j = mode >= 5 ? 2 : 0; j < 3; j++)
					CHECK(!memcmp(chunks[j].cpu_ptr, golden[j].cpu_ptr, chunks[j].destination.byte_size));
				CHECK(vrx_backend_cancel(&b));
				if (trial >= 0)
					printf("%d,%d,%s,%" PRIu64 "\n", run, trial, names[mode], elapsed);
			}
		}
	}
	CHECK(vrx_backend_fini(&b));
	SDL_ReleaseWindowFromGPUDevice(device, window);
	SDL_DestroyGPUDevice(device);
	SDL_DestroyWindow(window);
	SDL_Quit();
}
