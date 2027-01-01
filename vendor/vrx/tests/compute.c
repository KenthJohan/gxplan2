#include "submission.h"
#include "compute.h"
#include "../src/rendering/backend/internal.h"
#include <string.h>

/* Record actual SDL calls. No shader or native device is used in this suite. */
static unsigned                 created, released, operations;
static SDL_GPUComputePipeline  *bound_compute;
SDL_GPUComputePipeline *SDLCALL SDL_CreateGPUComputePipeline(SDL_GPUDevice *device, const SDL_GPUComputePipelineCreateInfo *info)
{
	assert(device && info->num_readonly_storage_buffers == 1 && info->num_readwrite_storage_buffers == 1);
	assert(info->threadcount_x == 1 && info->threadcount_y == 1 && info->threadcount_z == 1 && info->num_uniform_buffers == 1);
	return (SDL_GPUComputePipeline *)&gpu.buffers[100 + created++];
}

void SDLCALL SDL_ReleaseGPUComputePipeline(SDL_GPUDevice *device, SDL_GPUComputePipeline *p)
{
	assert(device && (void *)p == (void *)&gpu.buffers[100 + released++]);
}

void SDLCALL SDL_CopyGPUBufferToBuffer(SDL_GPUCopyPass *pass, const SDL_GPUBufferLocation *src, const SDL_GPUBufferLocation *dst, Uint32 bytes, bool cycle)
{
	assert(pass && !cycle && src->offset == dst->offset && bytes == 4);
	assert((operations == 0 && src->offset == 4) || (operations == 2 && src->offset == 8));
	++operations;
}

SDL_GPUComputePass *SDLCALL SDL_BeginGPUComputePass(SDL_GPUCommandBuffer *cmd, const SDL_GPUStorageTextureReadWriteBinding *textures,
Uint32 texture_count, const SDL_GPUStorageBufferReadWriteBinding *outputs, Uint32 count)
{
	assert(cmd && !textures && !texture_count && count == 1 && !outputs->cycle && operations == 1);
	assert((void *)outputs->buffer == (void *)&gpu.buffers[5]);
	return (SDL_GPUComputePass *)&gpu;
}

void SDLCALL SDL_BindGPUComputeStorageBuffers(SDL_GPUComputePass *pass, Uint32 first, SDL_GPUBuffer *const *inputs, Uint32 n)
{
	assert(pass && !first && n == 1 && (void *)inputs[0] == (void *)&gpu.buffers[4]);
}

void SDLCALL SDL_BindGPUComputePipeline(SDL_GPUComputePass *pass, SDL_GPUComputePipeline *p)
{
	assert(pass && (void *)p == (void *)&gpu.buffers[100]);
	bound_compute = p;
}

void SDLCALL SDL_PushGPUComputeUniformData(SDL_GPUCommandBuffer *cmd, Uint32 slot, const void *data, Uint32 size)
{
	const vrx_compute_ranges_t ranges = {{1, 2}, {2, 2}};
	assert(cmd && !slot && size == sizeof(ranges) && !memcmp(data, &ranges, size));
}

void SDLCALL SDL_DispatchGPUCompute(SDL_GPUComputePass *pass, Uint32 x, Uint32 y, Uint32 z)
{
	assert(pass && bound_compute && x == 2 && y == 1 && z == 1 && operations == 1);
	++operations;
}

void SDLCALL SDL_EndGPUComputePass(SDL_GPUComputePass *pass)
{
	assert(pass && operations == 2);
}

static void reject_stream(vrx_backend_t *b, vrx_t2cmd_list_t *list)
{
	size_t               span = sizeof(vrx_t2cmd_copy_buffer_t) + 2 * sizeof(vrx_t2cmd_op_t);
	vrx_t2cmd_dispatch_t cmd;
	uint8_t             *bytes = (uint8_t *)list->buffer;
	assert(list->head == span * 2 + sizeof(cmd));
	memcpy(&cmd, bytes + span, sizeof(cmd));
	assert(cmd.op == VRX_T2OP_DISPATCH && cmd.groups[0] == 2);
	/* Corrupt every field including unused bindings. */
	for (size_t j = 0; j < sizeof(cmd); j += 4) {
		bytes[span + j] ^= 1;
		assert(!vrx_backend_submit(b, list) && gpu.mapped && !operations);
		bytes[span + j] ^= 1;
	}
	/* Move the trailing copy across the dispatch, then remove the dispatch. */
	memmove(bytes + span, bytes + span + sizeof(cmd), span);
	memcpy(bytes + 2 * span, &cmd, sizeof(cmd));
	assert(!vrx_backend_submit(b, list) && gpu.mapped && !operations);
	list->head -= sizeof(cmd);
	assert(!vrx_backend_submit(b, list) && gpu.mapped && !operations);
	list->head += sizeof(cmd);
	memmove(bytes + span + sizeof(cmd), bytes + span, span);
	memcpy(bytes + span, &cmd, sizeof(cmd));
}

int main(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_compute_handle_t h;
	/* Entry point and literal LocalSize instructions for the creation double. */
	uint32_t code[] = {
	0x07230203,
	0x10000,
	0,
	6,
	0,
	0x5000f,
	5,
	1,
	0x6e69616d,
	0,
	0x60010,
	1,
	17,
	1,
	1,
	1,
	0x40047,
	5,
	11,
	25, /* WorkgroupSize */
	0x4002b,
	2,
	4,
	1,
	0x6002c,
	3,
	5,
	4,
	4,
	4,
	};
	vrx_compute_desc_t   shader = {code, sizeof(code), 1, 1};
	vrx_compute_limits_t limits = vrx_backend_capabilities(&b).compute;
	code[13]                    = limits.local[0] + 1;
	assert(!vrx_backend_compute_pipeline(&b, &shader, &h));
	code[13] = limits.local[0];
	code[14] = 2;
	assert(!vrx_backend_compute_pipeline(&b, &shader, &h));
	code[13] = code[14] = 1;
	code[23]            = 2; /* The built-in would override the validated size. */
	assert(!vrx_backend_compute_pipeline(&b, &shader, &h));
	code[23] = 1;
	code[24] = 0x60033; /* OpSpecConstantComposite */
	assert(!vrx_backend_compute_pipeline(&b, &shader, &h));
	code[24]      = 0x6002c;
	shader.writes = 4;
	assert(!vrx_backend_compute_pipeline(&b, &shader, &h));
	shader.writes                       = 1;
	b.state->compute.limits.invocations = 0;
	assert(!vrx_backend_compute_pipeline(&b, &shader, &h) && !created);
	b.state->compute.limits = limits;
	assert(vrx_backend_compute_pipeline(&b, &shader, &h));
	vrx_buffer_handle_t buffers[] = {test_buffer(&b, VRX_BUFFER_VERTEX, 16), test_buffer(&b, VRX_BUFFER_COMPUTE | VRX_BUFFER_VERTEX, 16), test_buffer(&b, VRX_BUFFER_COMPUTE, 16)};
	vrx_frame_t         frame;
	assert(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 512}));
	vrx_t2cmd_list_t list = {0};
	for (unsigned i = 0; i <= 11; i++) {
		vrx_graph_dispatch_t d      = read_pair(h);
		vrx_buffer_slice_t   output = {buffers[2], 8, 8};
		switch (i) {
		case 0:
			d.pipeline.id += 256;
			break;
		case 1:
			d.groups[1] = 0;
			break;
		case 2:
			d.groups[2] = limits.groups[2] + 1;
			break;
		case 3:
			d.pipeline.id = 0;
			break;
		case 4:
			output.buffer = buffers[0];
			break;
		case 5:
			output.byte_offset = 12;
			break;
		case 6:
			d.read_ranges[0].offset = 3;
			break;
		case 7:
			d.read_ranges[0] = (vrx_bytes_t){0};
			d.reads[0]       = 0;
			break;
		case 8:
			d.writes[2] = 5;
			break;
		case 9:
			d.prior[0] = 1;
			break;
		case 10:
			b.state->compute.limits.storage_bytes = 12;
			break;
		}
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.ring, (vrx_texture_view_t){0}));
		vrx_encoder_t e = vrx_frame_encoder(&frame, 0);
		adjacent_updates(e, buffers, d, output);
		if (i != 0)
			assert(vrx_graph_root(e, VRX_ROOT_READBACK, 5)); // Even a culled stale dispatch must fail.
		if (i == 11)
			break;
		assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL) && *vrx_logical_error());
		assert(!list.stats.declared_groups && !list.stats.live_groups);
		assert(vrx_backend_cancel(&b));
		b.state->compute.limits = limits;
	}
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE, NULL));
	assert(vrx_backend_release_compute(&b, h) && !vrx_backend_release_compute(&b, h));
	for (unsigned i = 0; i < 3; ++i)
		assert(vrx_buffer_release(b.resources, buffers[i]));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL));
	assert(list.stats.dispatches == 1 && list.stats.emitted_copies == 2);
	assert(list.stats.declared_groups == 3 && list.stats.live_groups == 3);
	reject_stream(&b, &list);
	outcome = SWAPCHAIN_FAILED;
	assert(vrx_backend_submit(&b, &list) && operations == 3 && !gpu.released && !released);
	vrx_compute_handle_t next;
	assert(vrx_backend_compute_pipeline(&b, &shader, &next) && next.id != h.id && vrx_binding_slot(next.id) == vrx_binding_slot(h.id));
	outcome = PRESENT;
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&b, &frame);
		assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL) && vrx_backend_submit(&b, &list));
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&b) && !released && !gpu.released);
	gpu.fail_wait = false;
	assert(vrx_backend_begin(&b) && released == 1 && gpu.released == 3);
	assert(vrx_backend_cancel(&b));
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_fini(&list);
	assert(vrx_backend_fini(&b) && released == 2);
}
