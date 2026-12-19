/* Offscreen public API test. Each row has two hardware instances. */
#include <vrx.h>
#include <vrx/vrx_sdlgpu.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>

enum { SIDE = 64,
	BYTES   = SIDE * SIDE * 4 };
static const uint32_t indexed_code[] =
#include "indexed_spv.h"
;
static const uint32_t array_code[] =
#include "array_spv.h"
;
static const uint32_t fragment_code[] =
#include "fragment_spv.h"
;

static vrx_pipeline_handle_t pipeline(vrx_renderer_t *r, bool array)
{
	SDL_GPUDevice *d  = vrx_sdlgpu_device(r);
	SDL_GPUShader *vs = SDL_CreateGPUShader(d, &(SDL_GPUShaderCreateInfo){
	                                           .code = (const Uint8 *)(array ? array_code : indexed_code), .code_size = array ? sizeof(array_code) : sizeof(indexed_code), .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX, .num_storage_buffers = array ? 0 : 2, .num_uniform_buffers = 1});
	SDL_GPUShader *fs = SDL_CreateGPUShader(d, &(SDL_GPUShaderCreateInfo){
	                                           .code = (const Uint8 *)fragment_code, .code_size = sizeof(fragment_code), .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT});
	assert(vs && fs);
	SDL_GPUVertexBufferDescription buffer = {.pitch = 8};
	SDL_GPUVertexAttribute         attr   = {.format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2};
	SDL_GPUColorTargetDescription  color  = {.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};
	vrx_pipeline_handle_t          h;
	assert(vrx_sdlgpu_pipeline(r, &(SDL_GPUGraphicsPipelineCreateInfo){.vertex_shader = vs, .fragment_shader = fs, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, .vertex_input_state = {.vertex_buffer_descriptions = &buffer, .num_vertex_buffers = 1, .vertex_attributes = &attr, .num_vertex_attributes = 1}, .target_info = {.color_target_descriptions = &color, .num_color_targets = 1}}, &h));
	SDL_ReleaseGPUShader(d, vs);
	SDL_ReleaseGPUShader(d, fs);
	return h;
}

static void check_pixels(SDL_GPUDevice *d, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download)
{
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(d);
	assert(cmd);
	SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
	assert(pass);
	SDL_DownloadFromGPUTexture(pass, &(SDL_GPUTextureRegion){.texture = target, .w = SIDE, .h = SIDE, .d = 1},
	&(SDL_GPUTextureTransferInfo){.transfer_buffer = download});
	SDL_EndGPUCopyPass(pass);
	assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(d));
	const uint8_t *pixels = SDL_MapGPUTransferBuffer(d, download, false);
	assert(pixels && pixels[1] == 0);
	for (unsigned y = 12; y < SIDE; y += 20)
		for (unsigned x = 16; x < SIDE; x += 32)
			assert(pixels[4 * (y * SIDE + x) + 1] == 255);
	SDL_UnmapGPUTransferBuffer(d, download);
}

static void run(SDL_GPUDevice *device, SDL_Window *window, SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, vrx_compile_mode_t mode)
{
	vrx_renderer_t *r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window, .device = device, .offscreen_target = target, .renderer.mode = mode});
	assert(r && vrx_renderer_capabilities(r).offscreen);
	vrx_render_draw_t     draw  = {.pipeline = pipeline(r, false)};
	vrx_pipeline_handle_t array = pipeline(r, true);
	assert(vrx_sdlgpu_material(r, &(vrx_sdlgpu_material_t){0}, &draw.material));
	vrx_phase_desc_t phase = {VRX_PHASE_STRICT};
	vrx_pass_desc_t  pass  = {.color = {.load = VRX_CLEAR, .store = VRX_STORE}, .phases = &phase, .phase_count = 1};
	for (unsigned frame = 0; frame < 4; ++frame) {
		assert(vrx_renderer_begin(r, &(vrx_frame_desc_t){&pass, 1}));
		vrx_encoder_t     e = vrx_renderer_encoder(r, 0);
		vrx_gring_slice_t v, i, m;
		assert(vrx_renderer_alloc(r, VRX_BUFFER_VERTEX, 100, 4, &v));
		assert(vrx_renderer_alloc(r, VRX_BUFFER_INDEX, 28, 4, &i));
		assert(vrx_renderer_transforms(r, 2, &m));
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
				vrx_render_draw_t last = draw;
				last.pipeline          = array;
				assert(vrx_render_array(e, last, &(vrx_gcmd_array_t){.geometry = g, .instance_count = 2, .model_matrix = {[5] = 1}}));
			} else {
				g.indices = i.destination;
				g.indices.byte_offset += row ? 16 : 2;
				g.index_format      = row ? VRX_INDEX_U32 : VRX_INDEX_U16;
				g.indices.byte_size = 3 * g.index_format;
				assert(vrx_render_indexed(e, draw, &(vrx_gcmd_indexed_t){.geometry = g, .instance_count = 2, .transforms = m.destination, .flags = row ? VRX_GCMD_INDEXED_LOGICAL_IDS : 0}));
			}
		}
		assert(vrx_renderer_end(r));
		vrx_compile_stats_t stats = vrx_renderer_stats(r).compile;
		assert(stats.pipeline_changes == 3 && stats.material_changes == 3 && stats.buffer_changes == 9);
		check_pixels(device, target, download);
	}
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
	assert(target && download);
	run(d, window, target, download, VRX_COMPILE_REFERENCE);
	run(d, window, target, download, VRX_COMPILE_OPTIMIZED);
	SDL_ReleaseGPUTransferBuffer(d, download);
	SDL_ReleaseGPUTexture(d, target);
	SDL_ReleaseWindowFromGPUDevice(d, window);
	SDL_DestroyGPUDevice(d);
	SDL_DestroyWindow(window);
	SDL_Quit();
}
