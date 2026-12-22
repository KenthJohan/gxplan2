/* Only this test links depth attachments into the demo pipeline and pass.
 * Draws are opaque, have distinct depths within a tile and no side effects. */
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include "../../support/gpu/vrx_gpu_pipeline.h"
#include <vulkan/vulkan.h>
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#ifndef SCALE
#define SCALE 1
#endif

enum { WIDTH = 800 * SCALE,
	HEIGHT   = 600 * SCALE,
	SIDE     = 8,
	TILES    = SIDE * SIDE,
	LAYERS   = 64,
	N        = TILES * LAYERS,
	STATES   = 8 };
static SDL_GPUTexture *depth;
#ifdef HEAVY
static const uint32_t fragment[] =
#include "heavy_spv.h"
;
#else
#define fragment triangle_frag
#endif

static bool visible(uint32_t pixel)
{
#ifdef HEAVY
	return (pixel & 0xff00ff00u) == 0xff00ff00u;
#else
	return pixel == 0xff00ff00u;
#endif
}

SDL_GPUGraphicsPipeline *__real_SDL_CreateGPUGraphicsPipeline(SDL_GPUDevice *, const SDL_GPUGraphicsPipelineCreateInfo *);
SDL_GPUGraphicsPipeline *__wrap_SDL_CreateGPUGraphicsPipeline(SDL_GPUDevice *device, const SDL_GPUGraphicsPipelineCreateInfo *src)
{
	SDL_GPUGraphicsPipelineCreateInfo info    = *src;
	info.target_info.has_depth_stencil_target = true;
	info.target_info.depth_stencil_format     = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
	info.depth_stencil_state                  = (SDL_GPUDepthStencilState){.enable_depth_test = true, .enable_depth_write = true, .compare_op = SDL_GPU_COMPAREOP_LESS};
	return __real_SDL_CreateGPUGraphicsPipeline(device, &info);
}

SDL_GPURenderPass *__real_SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *, const SDL_GPUColorTargetInfo *, Uint32, const SDL_GPUDepthStencilTargetInfo *);
SDL_GPURenderPass *__wrap_SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *cmd, const SDL_GPUColorTargetInfo *color, Uint32 count, const SDL_GPUDepthStencilTargetInfo *target)
{
	assert(!target && depth);
	SDL_GPUDepthStencilTargetInfo z = {.texture = depth, .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_DONT_CARE};
	return __real_SDL_BeginGPURenderPass(cmd, color, count, &z);
}

static void record(vrx_backend_t *b, vrx_encoder_t e, bool adverse, bool buckets)
{
	vrx_gring_slice_t v, i, m;
	assert(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, STATES * 3 * sizeof(vertex_t), 4}}, &v));
	assert(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 6, 4}}, &i));
	assert(vrx_gring_alloc(&b->ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, N, {1, 64, 64}}, &m));
	memcpy(i.cpu_ptr, (uint16_t[]){0, 1, 2}, 6);
	for (unsigned state = 0; state < STATES; state++) {
		float    green = state == 7 ? 1.f : 0.f;
		vertex_t tri[] = {{{0, -.8f}, {1 - green, green, 0}}, {{.8f, .8f}, {1 - green, green, 0}}, {{-.8f, .8f}, {1 - green, green, 0}}};
		memcpy((vertex_t *)v.cpu_ptr + state * 3, tri, sizeof(tri));
	}
	for (unsigned j = N; j--;) {
		unsigned tile = j % TILES, layer = j / TILES;
		unsigned state      = adverse ? 7 - (layer / 4) % 8 : 7 - layer % 8;
		float    matrix[16] = {[0] = 1.f / SIDE, [5] = 1.f / SIDE, [10] = 1, [15] = 1, [12] = (2.f * (tile % SIDE) + 1) / SIDE - 1, [13] = (2.f * (tile / SIDE) + 1) / SIDE - 1, [14] = (float)(layer + 1) / (LAYERS + 1)};
		memcpy((float *)m.cpu_ptr + j * 16, matrix, sizeof(matrix));
		vrx_gcmd_indexed_t draw = {
		.geometry       = {.vertices = {v.destination.buffer, v.destination.byte_offset + state * 60, 60},
		      .indices               = i.destination,
		      .vertex_stride         = sizeof(vertex_t),
		      .index_format          = VRX_INDEX_U16,
		      .count                 = 3},
		.instance_owner = m.instance_owner,
		.instances      = {m.destination.buffer, m.destination.byte_offset + j * 64, 64},
		.instance_count = 1,
		.flags          = VRX_GCMD_INDEXED_BATCHABLE};
		vrx_draw_t meta = {.sequence = j, .depth = layer, .material = state, .phase = buckets ? layer / 8 : 0};
		assert(vrx_encoder_indexed(e, meta, &draw));
	}
}

static void check(SDL_GPUDevice *device, SDL_GPUTexture *color, SDL_GPUTransferBuffer *download, bool first)
{
	static uint32_t       reference[WIDTH * HEIGHT];
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
	assert(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	assert(pass);
	SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = color, .w = WIDTH, .h = HEIGHT, .d = 1}, &(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
	SDL_EndGPUCopyPass(pass);
	assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
	const uint32_t *pixels = SDL_MapGPUTransferBuffer(device, download, false);
	assert(pixels);
	for (unsigned i = 0; i < TILES; i++) {
		unsigned x = (2 * (i % SIDE) + 1) * WIDTH / (2 * SIDE), y = (2 * (i / SIDE) + 1) * HEIGHT / (2 * SIDE);
		assert(visible(pixels[y * WIDTH + x]));
	}
	if (first) {
		unsigned covered = 0;
		for (unsigned i = 0; i < WIDTH * HEIGHT; i++) {
			assert(visible(pixels[i]) || pixels[i] == 0xff000000u);
			covered += visible(pixels[i]);
		}
		printf("covered=%u\n", covered);
		memcpy(reference, pixels, sizeof(reference));
	} else
		assert(!memcmp(reference, pixels, sizeof(reference)));
	SDL_UnmapGPUTransferBuffer(device, download);
}

int main(int argc, char **argv)
{
	assert(argc == 1 || (argc == 2 && !strcmp(argv[1], "reverse")));
	assert(SDL_Init(SDL_INIT_VIDEO));
	SDL_Window              *window   = SDL_CreateWindow("VRX opaque depth comparison", WIDTH, HEIGHT, SDL_WINDOW_HIDDEN);
	VkPhysicalDeviceFeatures features = {.occlusionQueryPrecise = true};
	SDL_GPUVulkanOptions     options  = {.vulkan_api_version = VK_API_VERSION_1_0, .vulkan_10_physical_device_features = &features};
	SDL_PropertiesID         props    = SDL_CreateProperties();
	assert(SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "vulkan"));
	assert(SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true));
	assert(SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false));
	assert(SDL_SetPointerProperty(props, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_OPTIONS_POINTER, &options));
	SDL_GPUDevice *device = SDL_CreateGPUDeviceWithProperties(props);
	SDL_DestroyProperties(props);
	assert(device && window && SDL_ClaimWindowForGPUDevice(device, window));
	SDL_GPUGraphicsPipeline *pipeline = grid_pipeline(device, window, fragment, sizeof(fragment), 0);
	assert(pipeline);
	SDL_GPUTextureCreateInfo texture = {.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GetGPUSwapchainTextureFormat(device, window), .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = WIDTH, .height = HEIGHT, .layer_count_or_depth = 1, .num_levels = 1};
	SDL_GPUTexture          *color   = SDL_CreateGPUTexture(device, &texture);
	texture.format                   = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
	texture.usage                    = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
	depth                            = SDL_CreateGPUTexture(device, &texture);
	SDL_GPUTransferBuffer *download  = SDL_CreateGPUTransferBuffer(device, &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = WIDTH * HEIGHT * 4});
	assert(color && depth && download);
	vrx_backend_t backend;
	assert(vrx_sdlgpu_init(&backend, device, window, &(vrx_frame_limits_t){1048576, 1024, 256, 524288, N + 3}));
	vrx_sdlgpu_material_t materials[STATES] = {0};
	*vrx_sdlgpu_views(&backend)             = (vrx_sdlgpu_views_t){&(vrx_sdlgpu_pipeline_t){pipeline, {1, 64, 64}}, 1, materials, STATES, color};
	vrx_frame_t frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, N, N * sizeof(vrx_gcmd_indexed_t)}));
	vrx_t2cmd_list_t list   = {0};
	unsigned         number = 0;
	vrx_phase_desc_t phases[8];
	for (unsigned p = 0; p < 8; p++)
		phases[p].order = VRX_PHASE_OPAQUE;
	for (unsigned i = 0; i < 4; i++) {
		unsigned        scene   = argc == 2 ? 3 - i : i;
		bool            adverse = scene < 2, buckets = scene % 2;
		vrx_pass_desc_t pass = {.color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 0, 1}}, .phases = phases, .phase_count = buckets ? 8 : 1};
		for (int sample = -5; sample < 101; sample++) {
			bool ref = sample == -5;
			assert(vrx_backend_begin(&backend));
			assert(vrx_frame_begin(&frame, backend.resources, &backend.ring, &(vrx_frame_desc_t){&pass, 1}));
			record(&backend, vrx_frame_encoder(&frame, 0), adverse, buckets);
			assert(vrx_frame_compile(&frame, &list, ref ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED));
			assert(vrx_backend_submit(&backend, &list));
			if (sample < -3 || sample == 100)
				check(device, color, download, number == 0);
			const vrx_compile_stats_t *t = &list.stats;
			assert(t->instances == N && t->emitted_draws == (ref ? N : buckets ? (adverse ? 16 : 64) :
			                                                                     8));
			printf("frame=%u scene=%s_%s sample=%d input=%u draws=%u instances=%" PRIu64 " requests=%u copies=%u useful_B=%" PRIu64 " transfer_B=%" PRIu64 " peak_B=%" PRIu64 " t1_B=%" PRIu64 " t2_B=%zu compile_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
			++number, adverse ? "cluster" : "cycle", buckets ? "buckets" : "state", sample, t->input_draws, t->emitted_draws, t->instances, t->requested_copies, t->emitted_copies, t->useful_bytes, t->transferred_bytes, t->peak_bytes, t->t1_bytes, list.head, t->compile_ns, backend.cpu_frame_ns);
		}
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&frame);
	assert(vrx_backend_fini(&backend));
	SDL_ReleaseGPUTransferBuffer(device, download);
	SDL_ReleaseGPUTexture(device, color);
	SDL_ReleaseGPUTexture(device, depth);
	SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
	SDL_ReleaseWindowFromGPUDevice(device, window);
	SDL_DestroyGPUDevice(device);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}
