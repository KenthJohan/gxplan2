#include "submission.h"
#include "compute.h"
#include "../src/backend/internal.h"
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
	vrx_t2cmd_list_t  list = {0};
	compute_fixture_t f;
	for (unsigned i = 0; i < 11; ++i) {
		vrx_logical_desc_t desc = adjacent_updates(&f, h, buffers);
		switch (i) {
		case 0:
			f.dispatch.pipeline.id += 256;
			break;
		case 1:
			f.dispatch.groups[1] = 0;
			break;
		case 2:
			f.dispatch.groups[2] = limits.groups[2] + 1;
			break;
		case 3:
			f.work[1].dispatch = NULL;
			break;
		case 4:
			f.v[4].extent.buffer.buffer = buffers[0];
			break;
		case 5:
			f.v[4].extent.buffer.byte_offset = f.uses[5].range.buffer.byte_offset = 12;
			break;
		case 6:
			f.uses[4].range.buffer.byte_offset = 3;
			break;
		case 7:
			f.work[1].accesses     = f.uses + 5;
			f.work[1].access_count = 1;
			break;
		case 8:
			f.uses[4].role = VRX_ACCESS_UNIFORM;
			break;
		case 9:
			f.work[1].requirements = VRX_REQUIRE_INDIRECT;
			break;
		case 10:
			b.state->compute.limits.storage_bytes = 12;
			break;
		}
		assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.transforms, &desc));
		assert(!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED) && *vrx_logical_error());
		assert(vrx_backend_cancel(&b));
		b.state->compute.limits = limits;
	}
	vrx_logical_desc_t desc = adjacent_updates(&f, h, buffers);
	assert(vrx_backend_begin(&b) && vrx_frame_begin_graph(&frame, b.resources, &b.transforms, &desc));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_REFERENCE));
	assert(vrx_backend_release_compute(&b, h) && !vrx_backend_release_compute(&b, h));
	for (unsigned i = 0; i < 3; ++i)
		assert(vrx_buffer_release(b.resources, buffers[i]));
	assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED));
	assert(list.stats.dispatches == 1 && list.stats.emitted_copies == 2);
	memset(&f, 0, sizeof(f));
	reject_stream(&b, &list);
	outcome = SWAPCHAIN_FAILED;
	assert(vrx_backend_submit(&b, &list) && operations == 3 && !gpu.released && !released);
	vrx_compute_handle_t next;
	assert(vrx_backend_compute_pipeline(&b, &shader, &next) && next.id != h.id && vrx_binding_slot(next.id) == vrx_binding_slot(h.id));
	outcome = PRESENT;
	for (unsigned i = 1; i < VRX_FRAMES_IN_FLIGHT; ++i) {
		test_begin(&b, &frame);
		assert(vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED) && vrx_backend_submit(&b, &list));
	}
	gpu.fail_wait = true;
	assert(!vrx_backend_begin(&b) && !released && !gpu.released);
	gpu.fail_wait = false;
	assert(vrx_backend_begin(&b) && released == 1 && gpu.released == 3);
	assert(vrx_backend_cancel(&b));
	vrx_frame_fini(&frame);
	vrx_t2cmd_list_free(&list);
	assert(vrx_backend_fini(&b) && released == 2);
}
