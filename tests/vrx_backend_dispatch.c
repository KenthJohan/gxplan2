#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>
#include <stdalign.h>

static int            token;
static unsigned       draws, vertex_binds, index_binds, storage_binds, uniforms, passes, pipeline_binds;
static SDL_GPUBuffer *vertex_buffer, *index_buffer_16, *index_buffer_32, *transform_buffer;
static SDL_GPUBuffer *ring_buffers[3];
static bool unmapped;
static unsigned uploads;
static alignas(256) unsigned char staging[768];

void SDLCALL SDL_UnmapGPUTransferBuffer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *transfer)
{
	assert(device && transfer);
	assert(staging[0] == 1 && staging[1] == 2 && staging[2] == 3 && staging[3] == 0);
	unmapped = true;
}

SDL_GPUCommandBuffer *SDLCALL SDL_AcquireGPUCommandBuffer(SDL_GPUDevice *device)
{
	assert(device);
	return (SDL_GPUCommandBuffer *)&token;
}

bool SDLCALL SDL_WaitAndAcquireGPUSwapchainTexture(SDL_GPUCommandBuffer *commands, SDL_Window *window,
SDL_GPUTexture **texture, Uint32 *width, Uint32 *height)
{
	assert(commands && window && !width && !height);
	assert(unmapped);
	*texture = (SDL_GPUTexture *)&token;
	return true;
}

SDL_GPUCopyPass *SDLCALL SDL_BeginGPUCopyPass(SDL_GPUCommandBuffer *commands)
{
	assert(commands && unmapped && uploads == 0);
	return (SDL_GPUCopyPass *)&token;
}

void SDLCALL SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *source,
const SDL_GPUBufferRegion *destination, bool cycle)
{
	assert(pass && source && source->transfer_buffer && source->offset == 0);
	assert(destination->buffer == ring_buffers[uploads] && destination->offset == 0 &&
	    destination->size == 544 && !cycle);
	++uploads;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass)
{
	assert(pass && uploads == 3);
}

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *commands,
const SDL_GPUColorTargetInfo *target, Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	assert(commands && target && count == 1 && !depth);
	assert(target->load_op == (passes == 0 ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD));
	++passes;
	return (SDL_GPURenderPass *)&token;
}

void SDLCALL SDL_EndGPURenderPass(SDL_GPURenderPass *pass)
{
	assert(pass);
}

void SDLCALL SDL_BindGPUGraphicsPipeline(SDL_GPURenderPass *pass, SDL_GPUGraphicsPipeline *pipeline)
{
	assert(pass && pipeline);
	++pipeline_binds;
}

void SDLCALL SDL_BindGPUVertexBuffers(SDL_GPURenderPass *pass, Uint32 slot,
const SDL_GPUBufferBinding *bindings, Uint32 count)
{
	assert(pass && slot == 0 && count == 1 && bindings->buffer == vertex_buffer);
	assert(bindings->offset == (draws == 1 ? 12u : 8u));
	++vertex_binds;
}

void SDLCALL SDL_BindGPUVertexStorageBuffers(SDL_GPURenderPass *pass, Uint32 slot,
SDL_GPUBuffer *const *buffers, Uint32 count)
{
	assert(pass && slot <= 1 && count == 1 && buffers[0] == transform_buffer);
	++storage_binds;
}

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *commands, Uint32 slot,
const void *data, Uint32 length)
{
	assert(commands && slot == 0);
	if (length == sizeof(uint32_t)) {
		const uint32_t expected[] = {28, 30};
		assert(draws == 0 || draws == 2);
		assert(*(const uint32_t *)data == expected[draws == 0 ? 0 : 1]);
	} else {
		assert(length == 16 * sizeof(float) && draws == 1);
		assert(((const float *)data)[0] == 2.0f);
	}
	++uniforms;
}

void SDLCALL SDL_BindGPUIndexBuffer(SDL_GPURenderPass *pass, const SDL_GPUBufferBinding *binding,
SDL_GPUIndexElementSize size)
{
	assert(pass && binding->buffer == (draws == 0 ? index_buffer_16 : index_buffer_32));
	assert(binding->offset == (draws == 0 ? 2u : 4u));
	assert(size == (draws == 0 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT));
	++index_binds;
}

void SDLCALL SDL_DrawGPUIndexedPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Sint32 vertex_offset, Uint32 first_instance)
{
	assert(pass && (draws == 0 || draws == 2));
	assert(count == (draws == 0 ? 3u : 5u) && instances == (draws == 0 ? 2u : 4u));
	assert(first == 0 && vertex_offset == 0 && first_instance == 0);
	++draws;
}

void SDLCALL SDL_DrawGPUPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances,
Uint32 first, Uint32 first_instance)
{
	assert(pass && draws == 1 && count == 7 && instances == 3 && first == 0 && first_instance == 0);
	++draws;
}

SDL_GPUFence *SDLCALL SDL_SubmitGPUCommandBufferAndAcquireFence(SDL_GPUCommandBuffer *commands)
{
	assert(commands);
	return (SDL_GPUFence *)&token;
}

int main(void)
{
	vrx_stream_t stream;
	assert(vrx_stream_init(&stream, 1, 4, 1024));
	vrx_t2cmd_list_t list;
	vrx_t2cmd_list_init(&list);
	vrx_t2_sdlgpu_t backend      = {0};
	backend.device                    = (SDL_GPUDevice *)&token;
	backend.window                    = (SDL_Window *)&token;
	backend.transfers[0]              = (SDL_GPUTransferBuffer *)&token;
	backend.frame_active              = true;
	assert(vrx_gring_allocator_init(&backend.ring, 0, sizeof(staging)));
	assert(vrx_transforms_init(&backend.transforms, &backend.ring));
	assert(vrx_transforms_begin(&backend.transforms, 0, staging));
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&backend.ring, VRX_GRING_VERTEX, 3, 1, &slice));
	memcpy(slice.cpu_ptr, "\1\2\3", 3);
	vrx_gring_slice_t transform_a, transform_b;
	assert(vrx_transforms_alloc(&backend.transforms, 2, &transform_a));
	assert(vrx_transforms_alloc(&backend.transforms, 4, &transform_b));
	memset(transform_a.cpu_ptr, 0, 2 * sizeof(float[16]));
	memset(transform_b.cpu_ptr, 0, 4 * sizeof(float[16]));
	((float *)transform_a.cpu_ptr)[0] = 1.0f;
	((float *)transform_b.cpu_ptr)[0] = 3.0f;
	ring_buffers[0] = backend.buffers[0].buffer = (SDL_GPUBuffer *)&backend.buffers[0];
	ring_buffers[1] = backend.buffers[1].buffer = (SDL_GPUBuffer *)&backend.buffers[1];
	ring_buffers[2] = (SDL_GPUBuffer *)&backend.buffers[2];
	backend.buffers[2] = (vrx_sdlgpu_buffer_t){ring_buffers[2], sizeof(staging) * VRX_FRAMES_IN_FLIGHT, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, 0};
	SDL_GPUGraphicsPipeline *pipeline = (SDL_GPUGraphicsPipeline *)&token;
	backend.pipelines                 = &pipeline;
	backend.pipeline_count            = 1;
	vrx_sdlgpu_material_t material    = {0};
	backend.materials                 = &material;
	backend.material_count            = 1;
	vertex_buffer                     = (SDL_GPUBuffer *)&backend.buffers[3];
	index_buffer_16                   = (SDL_GPUBuffer *)&backend.buffers[4];
	index_buffer_32                   = (SDL_GPUBuffer *)&backend.buffers[5];
	transform_buffer                  = ring_buffers[2];
	backend.buffers[3]                = (vrx_sdlgpu_buffer_t){vertex_buffer, 128, SDL_GPU_BUFFERUSAGE_VERTEX, 0};
	backend.buffers[4]                = (vrx_sdlgpu_buffer_t){index_buffer_16, 128, SDL_GPU_BUFFERUSAGE_INDEX, 2};
	backend.buffers[5]                = (vrx_sdlgpu_buffer_t){index_buffer_32, 128, SDL_GPU_BUFFERUSAGE_INDEX, 4};

	vrx_gcmd_indexed_t indexed = {
	.vbo_handle         = 3,
	.ibo_handle         = 4,
	.vertex_byte_offset = 8,
	.index_byte_offset  = 2,
	.count              = 3,
	.instance_count     = 2,
	.transform_index    = transform_a.byte_offset / sizeof(float[16]),
	};
	vrx_gcmd_array_t array = {
	.model_matrix       = {2},
	.vbo_handle         = 3,
	.vertex_byte_offset = 12,
	.count              = 7,
	.instance_count     = 3,
	};
	assert(vrx_stream_submit_array(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &array));
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 0), &indexed));
	indexed.transform_index   = transform_b.byte_offset / sizeof(float[16]);
	indexed.ibo_handle        = 5;
	indexed.index_byte_offset = 4;
	indexed.count             = 5;
	indexed.instance_count    = 4;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(1, 0, 0, 0), &indexed));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream, &backend.transforms));
	vrx_stream_clear(&stream);
	memset(stream.buckets[0].arena.buffer, 0, stream.buckets[0].arena.capacity);
	size_t list_size = list.head;
	uint8_t *list_buffer = list.buffer;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(list.head == list_size && list.buffer == list_buffer);
	assert(draws == 3 && vertex_binds == 3 && index_binds == 2 && storage_binds == 4 && uniforms == 3);
	assert(passes == 2 && pipeline_binds == 2 && backend.frame_index == 1 && uploads == 3);
	vrx_stream_fini(&stream);
	vrx_t2cmd_list_free(&list);
	vrx_transforms_fini(&backend.transforms);
	return 0;
}
