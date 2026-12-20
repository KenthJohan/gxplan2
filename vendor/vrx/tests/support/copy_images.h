#pragma once
#include "copies.h"
#include "../../src/backend/vulkan/internal.h"

/* Use a separate native command buffer to observe submitted bytes. */
static void check_bytes(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
vrx_buffer_slice_t slice, const void *expected_bytes)
{
	void *buffer = vrx_registry_native(r->backend.resources, slice.buffer);
	if (device) {
		SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(device);
		assert(cmd);
		SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
		assert(pass);
		SDL_DownloadFromGPUBuffer(pass, &(SDL_GPUBufferRegion){buffer, slice.byte_offset, slice.byte_size},
		&(SDL_GPUTransferBufferLocation){download, 0});
		SDL_EndGPUCopyPass(pass);
		assert(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device));
		const void *data = SDL_MapGPUTransferBuffer(device, download, false);
		assert(data && !memcmp(data, expected_bytes, slice.byte_size));
		SDL_UnmapGPUTransferBuffer(device, download);
	} else {
		test_begin(&images);
		VkMemoryBarrier read = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
		vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &read, 0, NULL, 0, NULL);
		vkCmdCopyBuffer(images.cmd, ((vkx_buffer_t *)buffer)->handle, images.download, 1, &(VkBufferCopy){.srcOffset = slice.byte_offset, .size = slice.byte_size});
		VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
		vkCmdPipelineBarrier(images.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
		test_finish(&images);
		void    *data;
		VkDevice d = images.context.gpu.device;
		assert(vkMapMemory(d, images.memory, 0, VK_WHOLE_SIZE, 0, &data) == VK_SUCCESS);
		assert(!memcmp(expected_bytes, data, slice.byte_size));
		vkUnmapMemory(d, images.memory);
	}
}

/* Copy a full seed, replace its middle word after another copy reads it,
 * and check both the captured old word and the complete patched result. */
static void copy_only(vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download)
{
	const uint32_t      seed[] = {101, 202, 303, 404};
	vrx_buffer_handle_t buffers[3];
	vrx_version_t       v[4] = {0};
	for (unsigned i = 0; i < 3; ++i) {
		assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){16, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, NULL}, i ? NULL : seed, buffers + i));
		v[i] = (vrx_version_t){.id = i + 1, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {buffers[i], 0, 16}}};
	}
	v[0].origin                  = VRX_IMPORTED_INITIALIZED;
	v[2].extent.buffer.byte_size = 4;
	v[3]                         = (vrx_version_t){.id = 4, .previous = 2, .extent = v[1].extent};
	vrx_access_t uses[]          = {
    transfer(1, VRX_READ, 0, 16), transfer(2, VRX_WRITE, 0, 16),
    transfer(2, VRX_READ, 4, 4), transfer(3, VRX_WRITE, 0, 4),
    transfer(1, VRX_READ, 12, 4), transfer(4, VRX_WRITE, 4, 4)};
	vrx_work_t           work[]  = {copy_work(1, uses + 4), copy_work(5, uses + 2), copy_work(3, uses)};
	vrx_root_t           roots[] = {{VRX_ROOT_EXPORT, 3}, {VRX_ROOT_READBACK, 4}};
	vrx_logical_desc_t   desc    = {.versions = v, .version_count = 4, .work = work, .work_count = 3, .roots = roots, .root_count = 2};
	vrx_backend_state_t *state   = r->backend.state;
	unsigned             slot    = state->slot;
	assert(vrx_renderer_begin_graph(r, &desc) && vrx_renderer_end(r));
	assert(state->pending[slot] && state->slot == (slot + 1) % VRX_FRAMES_IN_FLIGHT);
	assert(vrx_renderer_stats(r).compile.emitted_copies == 3);
	check_bytes(r, device, download, v[2].extent.buffer, seed + 1);
	check_bytes(r, device, download, v[3].extent.buffer, (uint32_t[]){101, 404, 303, 404});
	desc.root_count = 0;
	slot            = state->slot;
	assert(vrx_renderer_begin_graph(r, &desc) && vrx_renderer_end(r));
	assert(!vrx_renderer_stats(r).command_bytes && state->slot == slot && !state->pending[slot]);
	/* Each move is disjoint, but merging the two would overlap and
	 * lose the RAW edge. Read the updated word back as the next source. */
	v[1]               = (vrx_version_t){.id = 2, .previous = 1, .extent = v[0].extent};
	v[2]               = (vrx_version_t){.id = 3, .previous = 2, .extent = v[0].extent};
	uses[0]            = transfer(1, VRX_READ, 0, 4);
	uses[1]            = transfer(2, VRX_WRITE, 4, 4);
	uses[2]            = transfer(2, VRX_READ, 4, 4);
	uses[3]            = transfer(3, VRX_WRITE, 8, 4);
	desc.version_count = 3;
	desc.work          = (vrx_work_t[]){copy_work(1, uses + 2), copy_work(2, uses)};
	desc.work_count    = 2;
	desc.root_count    = 1;
	assert(vrx_renderer_begin_graph(r, &desc) && vrx_renderer_end(r));
	assert(vrx_renderer_stats(r).compile.emitted_copies == 2);
	check_bytes(r, device, download, v[2].extent.buffer, (uint32_t[]){101, 101, 101, 404});
	for (unsigned i = 0; i < 3; ++i)
		assert(vrx_renderer_release_buffer(r, buffers[i]));
}

/* Two hardware instances read adjacent matrices. Only the first update
 * makes instance zero valid. The second invalidates instance one. */
static void copy_images(vrx_renderer_t *r, vrx_render_draw_t draw, SDL_GPUDevice *device,
SDL_GPUTexture *target, SDL_GPUTransferBuffer *download, vrx_compile_mode_t mode)
{
	vrx_material_views_t red_pair;
	assert(vrx_renderer_material_views(r, draw.material, &red_pair));
	for (unsigned between = 0; between <= 1; ++between) {
		vrx_texture_view_t color = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
		vrx_version_t      v[10] = {0};
		vrx_access_t       uses[6];
		vrx_logical_draw_t d;
		vrx_attachment_t   a      = {.view = color, .output = 10, .clear = {0, 0, 1, 1}};
		vrx_work_t         work[] = {
        copy_work(2, uses + 2), {.id = 9, .render = &(vrx_render_group_t){&a, 1, &d, 1}},
        copy_work(1, uses), copy_work(12, uses + 4)};
		vrx_logical_phase_t phase   = {1, VRX_PHASE_STRICT, &work[1].id, 1};
		vrx_root_t          roots[] = {{VRX_ROOT_READBACK, 8}, {VRX_ROOT_EXPORT, 10}};
		vrx_logical_desc_t  desc    = {.versions = v, .version_count = 10, .work = work, .work_count = 4, .roots = roots, .root_count = 2, .passes = &(vrx_logical_pass_t){1, &phase, 1}, .pass_count = 1};
		assert(vrx_renderer_begin_graph(r, &desc));
		vrx_gring_slice_t input[6];
		for (unsigned i = 0; i < 3; ++i)
			assert(vrx_renderer_alloc(r, VRX_BUFFER_VERTEX, i == 2 ? 4 : 64, 4, input + i));
		assert(vrx_renderer_alloc(r, VRX_BUFFER_VERTEX, 24, 4, input + 3));
		assert(vrx_renderer_alloc(r, VRX_BUFFER_INDEX, 6, 2, input + 4));
		assert(vrx_renderer_transforms(r, 4, input + 5));
		float old[64], final[64];
		memset(old, 0x35, sizeof(old));
		old[16] = 0;
		old[21] = old[37] = 1;
		old[32]           = 2;
		memcpy(final, old, sizeof(final));
		final[16] = 1;
		final[32] = 0;
		final[60] = 5;
		memcpy(input[0].cpu_ptr, final + 16, 64);
		memcpy(input[1].cpu_ptr, final + 32, 64);
		memcpy(input[2].cpu_ptr, final + 60, 4);
		memcpy(input[3].cpu_ptr, (float[]){0, 0, 1, 0, 2, 0}, 24);
		memcpy(input[4].cpu_ptr, (uint16_t[]){0, 1, 2}, 6);
		memcpy(input[5].cpu_ptr, old, sizeof(old));
		for (unsigned i = 0; i < 6; ++i)
			assert(vrx_renderer_producer_version(r, input[i].request, i + 1, v + i));
		v[6] = (vrx_version_t){.id = 7, .previous = 6, .extent = v[5].extent};
		v[7] = (vrx_version_t){.id = 8, .previous = 7, .extent = v[5].extent};
		v[8] = (vrx_version_t){.id = 9, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = red_pair.views[0]}};
		v[9] = (vrx_version_t){.id = 10, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}};
		for (unsigned i = 0; i < 3; ++i) {
			vrx_buffer_slice_t src = input[i].destination;
			uses[2 * i]            = transfer(i + 1, VRX_READ, src.byte_offset, src.byte_size);
			uses[2 * i + 1]        = transfer(i ? 8 : 7, VRX_WRITE, input[5].destination.byte_offset + (unsigned[]){64, 128, 240}[i], src.byte_size);
		}
		vrx_buffer_slice_t matrices = input[5].destination;
		matrices.byte_offset += 64;
		matrices.byte_size = 128;
		vrx_geometry_t g   = {.vertices = input[3].destination, .indices = input[4].destination, .vertex_stride = 8, .count = 3, .index_format = VRX_INDEX_U16};
		d                  = (vrx_logical_draw_t){.geometry = g, .vertices = 4, .indices = 5, .material = red_pair, .samples = (vrx_version_id_t[]){9, 9}, .transforms = matrices, .matrices = between ? 7 : 8, .instance_count = 2, .handles = {draw.pipeline, draw.material}};
		draw.work          = 9;
		draw.sequence      = 0;
		assert(vrx_render_indexed(vrx_renderer_encoder(r, 0), draw, &(vrx_gcmd_indexed_t){g, matrices, 2, 0}));
		assert(vrx_renderer_compile(r));
		vrx_compile_stats_t stats     = vrx_renderer_stats(r).compile;
		unsigned            scheduled = between || mode == VRX_COMPILE_REFERENCE ? 3 : 2;
		assert(stats.requested_copies == 10 && stats.emitted_copies == scheduled + (mode == VRX_COMPILE_REFERENCE ? 7 : 3));
		assert(stats.transferred_bytes == 156 + 8 + 256 + 32 + 132 && stats.useful_bytes + 2 == stats.transferred_bytes);
		assert(vrx_renderer_submit(r));
		check_bytes(r, device, download, input[5].destination, final);
		uint8_t pixels[BYTES];
		if (device)
			download_sdl(device, target, download, pixels);
		else
			test_download(&images, pixels);
		/* Row zero of the independent explicit control, with the other
		 * rows cleared. The shader encodes matrix validity in green. */
		for (unsigned y = 0; y < SIDE; ++y)
			for (unsigned x = 0; x < SIDE; ++x) {
				unsigned i       = 4 * (y * SIDE + x);
				uint8_t  want[4] = {0, 0, 255, 255};
				if (y >= 42)
					memcpy(want, expected + i, 4);
				if (!between && x >= SIDE / 2)
					want[1] = 0;
				assert(!memcmp(pixels + i, want, 4));
			}
	}
	copy_only(r, device, download);
}
