/* Offscreen public API test. Each row has two hardware instances. */
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>

enum { SIDE = 64,
	BYTES   = SIDE * SIDE * 4 };
#include "vulkan_images.h"

static test_images_t images;
#ifdef VRX_TEST_PLACEMENT
#include "placement.h"
#endif
#include "id_pipeline.h"
static uint8_t        expected[BYTES];
static const uint32_t indexed_code[] =
#include "indexed_spv.h"
;
static const uint32_t array_code[] =
#include "array_spv.h"
;
static vrx_pipeline_handle_t pipeline(vrx_renderer_t *r, bool array, bool native)
{
	return array ? make_pipeline(r, native, array_code, sizeof array_code, (vrx_layout_t){0}) :
	               make_pipeline(r, native, indexed_code, sizeof indexed_code, (vrx_layout_t){1, 64, 64});
}

#include "graph_images.h"
#include "copy_images.h"
#include "compute_images.h"
#ifndef VRX_TEST_PLACEMENT
#include "instance_images.h"
#include "table_images.h"
#include "visibility_images.h"
#include "transient_images.h"
#include "element_images.h"
#include "temporal_images.h"
#endif
#ifdef VRX_TEST_WINDOWS
#include "compute_window.h"
#endif

static void run(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, vrx_compile_mode_t mode)
{
	bool            native = !device;
	vrx_renderer_t *r;
	if (native) {
#ifdef VRX_TEST_PLACEMENT
		r = placement_renderer(mode);
#else
		r = vrx_vulkan_create(&(vrx_vulkan_desc_t){.context = images.context, .renderer.mode = mode});
#endif
	} else
		r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){
		.window                  = window,
		.device                  = device,
		.offscreen_target        = target,
		.indirect_first_instance = true,
		.renderer.mode           = mode});
	assert(r && vrx_renderer_capabilities(r).offscreen);
	vrx_texture_handle_t  colors[]  = {vrx_texture_identity(), vrx_texture_identity()};
	vrx_render_draw_t     draw      = {.pipeline = pipeline(r, false, native), .material = material(r, native, false, colors)};
	vrx_pipeline_handle_t array     = pipeline(r, true, native);
	vrx_material_handle_t alternate = material(r, native, true, colors);
	vrx_phase_desc_t      phase     = {VRX_PHASE_STRICT};
	vrx_pass_desc_t       passes[]  = {
    {.id = 2, .color = {.load = VRX_LOAD_DISCARD, .store = VRX_STORE_DISCARD}, .phases = &phase, .phase_count = 1},
    {.id = 0, .color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0, 0, 1, 1}}, .phases = &phase, .phase_count = 1},
    {.id = 1, .color = {.load = VRX_LOAD, .store = VRX_STORE}, .phases = &phase, .phase_count = 1}};
	vrx_frame_desc_t desc = {passes, 3};
	assert(vrx_renderer_begin(r, &desc));
	vrx_encoder_t expired = vrx_renderer_encoder(r, 0);
#ifdef VRX_TEST_PLACEMENT
	if (native) {
		marker(r, 77);
		assert(vrx_renderer_compile(r));
	}
#endif
	assert(vrx_renderer_cancel(r));
	for (unsigned frame = 0; frame < 6; frame++) {
#ifdef VRX_TEST_PLACEMENT
		if (native && frame == VRX_FRAMES_IN_FLIGHT) {
			fail_wait = true;
			assert(!vrx_renderer_begin(r, &desc) && !r->backend.ring.mapped_base);
			fail_wait = false;
		}
		if (native) {
			/* Abandon a partial write in each retired slot. Direct stores
			 * can change physical bytes, never the next generation's log. */
			assert(vrx_renderer_begin(r, &desc));
			vrx_gring_slice_t abandoned;
			assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 4, 4}}, &abandoned));
			assert(abandoned.destination.byte_offset == frame % VRX_FRAMES_IN_FLIGHT * PARTITION);
			memset(abandoned.cpu_ptr, 0xcd, 2);
			assert(vrx_renderer_cancel(r));
		}
#endif
		assert(vrx_renderer_begin(r, &desc));
		vrx_encoder_t     e = vrx_renderer_encoder(r, 0);
		vrx_gring_slice_t v, i, m;
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_VERTEX, 1, {0, 100, 4}}, &v));
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INDEX, 1, {0, 28, 4}}, &i));
#ifdef VRX_TEST_PLACEMENT
		if (native)
			marker(r, frame);
#endif
		assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 2, {1, 64, 64}}, &m));
#ifdef VRX_TEST_PLACEMENT
		if (native)
			marker(r, frame + 16);
#endif
		memset(v.cpu_ptr, 0, 100);
		memset(i.cpu_ptr, 0, 28);
		memset(m.cpu_ptr, 0, 128);
		float *models = m.cpu_ptr;
		models[0] = models[5] = models[21] = 1;
		models[16]                         = 2;
		memcpy((char *)i.cpu_ptr + 2, (uint16_t[]){0, 1, 2}, 6);
		memcpy((char *)i.cpu_ptr + 16, (uint32_t[]){2, 1, 0}, 12);
		for (unsigned row = 0; row < 3; ++row) {
			unsigned offset = (unsigned[]){4, 40, 76}[row];
			memcpy((char *)v.cpu_ptr + offset, (float[]){0, row, 1, row, 2, row}, 24);
			vrx_geometry_t g = {.vertices = v.destination, .vertex_stride = 8, .count = 3};
			g.vertices.byte_offset += offset;
			g.vertices.byte_size = 24;
			draw.sequence        = 40 + row;
			if (row == 2) {
				vrx_render_draw_t last     = draw;
				last.pipeline              = array;
				last.pass                  = 1;
				vrx_gcmd_array_t particles = {.geometry = g, .instance_count = 2, .model_matrix = {[5] = 1}};
				assert(!vrx_render_array(expired, last, &particles));
				assert(vrx_render_array(e, last, &particles));
				last.material = alternate;
				last.sequence++;
				assert(vrx_render_array(e, last, &particles));
				if (frame == 5) {
					assert(vrx_renderer_release_pipeline(r, array));
					assert(!vrx_render_array(e, last, &particles));
					assert(vrx_renderer_release_material(r, alternate));
					assert(!vrx_renderer_release_material(r, alternate));
				}
			} else {
				g.indices = i.destination;
				g.indices.byte_offset += row ? 16 : 2;
				g.index_format      = row ? VRX_INDEX_U32 : VRX_INDEX_U16;
				g.indices.byte_size = 3 * g.index_format;
				if (row && frame % 2) {
					/* Two logical draws share geometry and select consecutive matrices.
					 * Only optimized compilation may issue a single hardware draw. */
					for (unsigned j = 0; j < 2; j++) {
						vrx_buffer_slice_t one = m.destination;
						one.byte_offset += 64 * j;
						one.byte_size = 64;
						draw.sequence = 42 + j;
						assert(vrx_render_indexed(e, draw, &(vrx_gcmd_indexed_t){.geometry = g, .instance_count = 1, .instance_owner = m.instance_owner, .instances = one, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE}));
					}
				} else
					assert(vrx_render_indexed(e, draw, &(vrx_gcmd_indexed_t){.geometry = g, .instance_count = 2, .instance_owner = m.instance_owner, .instances = m.destination, .flags = row ? VRX_GCMD_INDEXED_LOGICAL_IDS : 0}));
			}
		}
#ifdef VRX_TEST_PLACEMENT
		if (native) {
			corrupt_generation = true;
			assert(!vrx_renderer_compile(r));
			corrupt_generation = false;
		}
#endif
		assert(vrx_renderer_compile(r) && vrx_renderer_compile(r));
#ifdef VRX_TEST_PLACEMENT
		if (native) {
			check_writes(r, frame, mode);
			reject_corruption(r);
		}
#endif
		assert(vrx_renderer_submit(r));
#ifdef VRX_TEST_PLACEMENT
		if (native)
			check_publication(r, frame, mode);
#endif
		vrx_compile_stats_t stats = vrx_renderer_stats(r).compile;
		assert(stats.batches == (frame % 2 && mode == VRX_COMPILE_OPTIMIZED));
		assert(stats.emitted_draws == 4 + (frame % 2 && mode == VRX_COMPILE_REFERENCE ? 1u : 0u));
		assert(stats.pipeline_changes == 3 && stats.material_changes == 4 && stats.buffer_changes == 9 && stats.sampler_changes == 7);
		if (frame == 2) {
			/* Swap the compact material indices while earlier slots retain both sets. */
			assert(vrx_renderer_release_material(r, draw.material) && vrx_renderer_release_material(r, alternate));
			alternate     = material(r, native, true, colors);
			draw.material = material(r, native, false, colors);
		}
		if (frame == 0 || frame >= 4) {
			uint8_t pixels[BYTES];
			if (native)
				test_download(&images, pixels);
			else
				download_sdl(device, target, download, pixels);
			assert(!pixels[0] && !pixels[1] && pixels[2] == 255 && pixels[3] == 255);
			for (unsigned y = 12; y < SIDE; y += 20)
				for (unsigned x = 16; x < SIDE; x += 32) {
					const uint8_t *p = pixels + 4 * (y * SIDE + x);
					assert(p[0] == 255 && p[1] == 255 && p[2] == (y == 12 ? 255 : 0) && p[3] == 255);
				}
			if (!native && mode == VRX_COMPILE_REFERENCE && !frame)
				memcpy(expected, pixels, BYTES);
			else
				assert(!memcmp(expected, pixels, BYTES));
		}
	}
#ifdef VRX_TEST_PLACEMENT
	if (native)
		check_partitions(r);
#endif
	array                      = pipeline(r, true, native);
	alternate                  = material(r, native, true, colors);
	vrx_execution_plan_t *plan = image_plan();
	assert(plan);
	graph_images(NULL, r, draw, alternate, array, device, target, download);
	graph_images(plan, r, draw, alternate, array, device, target, download);
	vrx_plan_release(plan);
	copy_images(r, draw, device, target, download, mode);
	compute_images(r, draw, array, device, target, download);
#ifndef VRX_TEST_PLACEMENT
	transient_images(r, device, download, draw.material, array, mode);
	element_images(r, device, download, draw.material, alternate, array);
	element_layouts(r, device, download, draw.material, alternate);
	temporal_images(r, device, download, draw.material);
	instance_images(r, draw, device, target, download);
	table_images(r, draw, device, target, download, mode, false);
	table_images(r, draw, device, target, download, mode, true);
	vrx_capabilities_t caps = vrx_renderer_capabilities(r);
	if (native)
		assert(!caps.indirect_first_instance && !caps.indirect_count && caps.max_indirect_draws == 1);
	for (unsigned mode = 0; mode <= VRX_INDIRECT_COUNTED; mode++) {
		if (mode && (!caps.indirect_first_instance || caps.max_indirect_draws < 3 || (mode == VRX_INDIRECT_COUNTED && !caps.indirect_count)))
			continue;
		for (unsigned reuse = 0; reuse < 2; reuse++)
			for (unsigned scan = 0; scan < 2; scan++)
				visibility_images(r, draw.material, device, target, download, reuse, mode, scan);
	}
#endif
	assert(vrx_renderer_destroy(r));
}

int main(void)
{
	assert(SDL_Init(SDL_INIT_VIDEO));
	SDL_Window    *window = SDL_CreateWindow("VRX shader IDs", SIDE, SIDE, SDL_WINDOW_HIDDEN);
	SDL_GPUDevice *d      = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, "vulkan");
	assert(window && d && SDL_ClaimWindowForGPUDevice(d, window));
	SDL_GPUTexture        *target   = SDL_CreateGPUTexture(d, &(SDL_GPUTextureCreateInfo){
	                                                          .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = SIDE, .height = SIDE, .layer_count_or_depth = 1, .num_levels = 1});
	SDL_GPUTransferBuffer *download = SDL_CreateGPUTransferBuffer(d, &(SDL_GPUTransferBufferCreateInfo){
	                                                                 .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = BYTES});
	red                             = solid(d, (SDL_FColor){1, 0, 0, 1});
	blue                            = solid(d, (SDL_FColor){0, 0, 1, 1});
	sampler                         = SDL_CreateGPUSampler(d, &(SDL_GPUSamplerCreateInfo){0});
	assert(target && download && sampler);
	run(d, window, target, download, VRX_COMPILE_REFERENCE);
	run(d, window, target, download, VRX_COMPILE_OPTIMIZED);
#ifdef VRX_TEST_WINDOWS
	assert(SDL_ShowWindow(window));
	compute_window(d, window, download, VRX_COMPILE_REFERENCE);
	compute_window(d, window, download, VRX_COMPILE_OPTIMIZED);
#endif
	SDL_ReleaseGPUSampler(d, sampler);
	SDL_ReleaseGPUTexture(d, red);
	SDL_ReleaseGPUTexture(d, blue);
	SDL_ReleaseGPUTransferBuffer(d, download);
	SDL_ReleaseGPUTexture(d, target);
	SDL_ReleaseWindowFromGPUDevice(d, window);
	SDL_DestroyGPUDevice(d);
	SDL_DestroyWindow(window);
	vrx_renderer_t *owner = vrx_vulkan_create(&(vrx_vulkan_desc_t){.context.target.extent = {SIDE, SIDE}, .debug = true});
	assert(owner);
	test_images_init(&images, *vrx_vulkan_context(owner));
#ifdef VRX_TEST_PLACEMENT
	vrx_vulkan_desc_t shared = {.context = images.context, .renderer.limits = {768, 256, 256, PARTITION, 16}};
	vkx_t            *state  = vkx_open(&shared, true);
	assert(state);
	state->placement.producers = VKX_LOCAL;
	assert(!vrx_renderer_open(&state->base, &shared.renderer));
	assert(strstr(SDL_GetError(), "mirrored"));
	shared.renderer.limits.staging_bytes = 1024;
	state                                = vkx_open(&shared, true);
	assert(state);
	VkDeviceMemory memory;
	assert(!vkx_memory(state, (VkMemoryRequirements){.memoryTypeBits = 0}, VKX_MAPPED_LOCAL, 0, &memory));
	assert(vkx_storage_placement(VKX_DIRECT, true).producers == VKX_STAGING);
	assert(vkx_storage_placement(VKX_LOCAL, true).producers == VKX_STAGING);
	assert(vkx_storage_placement(VKX_DIRECT, false).records == VKX_STAGING);
	state->placement            = vkx_storage_placement(VKX_LOCAL, false);
	state->extra_staging_budget = 1024 * VRX_FRAMES_IN_FLIGHT - 1;
	assert(!vrx_renderer_open(&state->base, &shared.renderer));
	assert(strstr(SDL_GetError(), "additional staging budget"));
	const vkx_placement_t policies[] = {{0}, {VKX_LOCAL, VKX_STAGING}, {VKX_STAGING, VKX_LOCAL}, {VKX_LOCAL, VKX_LOCAL},
	{VKX_COPY_LOCAL, VKX_COPY_LOCAL}, {VKX_DIRECT, VKX_STAGING}, {VKX_DIRECT, VKX_DIRECT}, {VKX_COPY_DIRECT, VKX_COPY_DIRECT}};
	for (unsigned i = 0; i < SDL_arraysize(policies); ++i) {
		placement = policies[i];
#endif
		run(NULL, NULL, NULL, NULL, VRX_COMPILE_REFERENCE);
		run(NULL, NULL, NULL, NULL, VRX_COMPILE_OPTIMIZED);
#ifdef VRX_TEST_PLACEMENT
	}
#endif
#ifndef VRX_TEST_PLACEMENT
	// Only the owner knows which optional features were enabled.
	vrx_capabilities_t               caps     = vrx_renderer_capabilities(owner);
	VkPhysicalDeviceVulkan12Features v12      = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
	VkPhysicalDeviceFeatures2        features = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &v12};
	vkGetPhysicalDeviceFeatures2(images.context.gpu.physical, &features);
	assert(caps.indirect_first_instance == !!features.features.drawIndirectFirstInstance);
	assert(caps.indirect_count == !!(features.features.multiDrawIndirect && caps.indirect_first_instance && v12.drawIndirectCount));
	if (caps.indirect_first_instance && caps.max_indirect_draws >= 3) {
		vrx_material_handle_t paint = material(owner, true, false, (vrx_texture_handle_t[]){vrx_texture_identity(), vrx_texture_identity()});
		for (unsigned m = VRX_INDIRECT_INDIVIDUAL; m <= (caps.indirect_count ? VRX_INDIRECT_COUNTED : VRX_INDIRECT_FIXED); m++)
			for (unsigned reuse = 0; reuse < 2; reuse++)
				for (unsigned ref = 0; ref < 2; ref++) {
					owner->mode = ref ? VRX_COMPILE_REFERENCE : VRX_COMPILE_OPTIMIZED;
					for (unsigned scan = 0; scan < 2; scan++)
						visibility_images(owner, paint, NULL, NULL, NULL, reuse, m, scan);
				}
	}
#endif
	test_images_fini(&images);
	assert(vrx_renderer_destroy(owner));
#ifdef VRX_TEST_WINDOWS
	window = SDL_CreateWindow("VRX compute presentation", SIDE, SIDE, SDL_WINDOW_VULKAN);
	assert(window);
	compute_window(NULL, window, NULL, VRX_COMPILE_REFERENCE);
	compute_window(NULL, window, NULL, VRX_COMPILE_OPTIMIZED);
	SDL_DestroyWindow(window);
#endif
	SDL_Quit();
}
