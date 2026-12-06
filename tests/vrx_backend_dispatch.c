#include <vrx.h>
#include <SDL3/SDL.h>
#include <assert.h>
#include <string.h>
#include <stdalign.h>

static int            token;
static unsigned       draws, vertex_binds, index_binds, uniforms, passes, pipeline_binds;
static SDL_GPUBuffer *vertex_buffer, *index_buffer_16, *index_buffer_32;
static bool unmapped;
static unsigned uploads;
static alignas(256) unsigned char staging[256];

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
	assert(destination->buffer && destination->offset == 0 && destination->size == 4 && !cycle);
	++uploads;
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass)
{
	assert(pass && uploads == 2);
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

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *commands, Uint32 slot,
const void *data, Uint32 length)
{
	assert(commands && slot == 0 && length == 16 * sizeof(float));
	assert(((const float *)data)[0] == (float)(draws + 1));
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
	assert(vrx_gring_begin(&backend.ring, 0, staging));
	vrx_gring_slice_t slice;
	assert(vrx_gring_alloc(&backend.ring, VRX_GRING_VERTEX, 3, 1, &slice));
	memcpy(slice.cpu_ptr, "\1\2\3", 3);
	backend.buffers[0].buffer = (SDL_GPUBuffer *)&token;
	backend.buffers[1].buffer = (SDL_GPUBuffer *)&token;
	SDL_GPUGraphicsPipeline *pipeline = (SDL_GPUGraphicsPipeline *)&token;
	backend.pipelines                 = &pipeline;
	backend.pipeline_count            = 1;
	vrx_sdlgpu_material_t material    = {0};
	backend.materials                 = &material;
	backend.material_count            = 1;
	vertex_buffer                     = (SDL_GPUBuffer *)&backend.buffers[2];
	index_buffer_16                   = (SDL_GPUBuffer *)&backend.buffers[3];
	index_buffer_32                   = (SDL_GPUBuffer *)&backend.buffers[4];
	backend.buffers[2]                = (vrx_sdlgpu_buffer_t){vertex_buffer, 128, SDL_GPU_BUFFERUSAGE_VERTEX, 0};
	backend.buffers[3]                = (vrx_sdlgpu_buffer_t){index_buffer_16, 128, SDL_GPU_BUFFERUSAGE_INDEX, 2};
	backend.buffers[4]                = (vrx_sdlgpu_buffer_t){index_buffer_32, 128, SDL_GPU_BUFFERUSAGE_INDEX, 4};

	vrx_gcmd_indexed_t indexed = {
	.model_matrix       = {1},
	.vbo_handle         = 2,
	.ibo_handle         = 3,
	.vertex_byte_offset = 8,
	.index_byte_offset  = 2,
	.count              = 3,
	.instance_count     = 2,
	};
	vrx_gcmd_array_t array = {
	.model_matrix       = {2},
	.vbo_handle         = 2,
	.vertex_byte_offset = 12,
	.count              = 7,
	.instance_count     = 3,
	};
	assert(vrx_stream_submit_array(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 1), &array));
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(0, 0, 0, 0), &indexed));
	indexed.model_matrix[0]   = 3;
	indexed.ibo_handle        = 4;
	indexed.index_byte_offset = 4;
	indexed.count             = 5;
	indexed.instance_count    = 4;
	assert(vrx_stream_submit_indexed(&stream, 0, VRX_KEY_MAKE(1, 0, 0, 0), &indexed));
	vrx_stream_rsort(&stream);
	assert(vrx_t2cmd_compile(&list, &stream));
	vrx_stream_clear(&stream);
	memset(stream.buckets[0].arena.buffer, 0, stream.buckets[0].arena.capacity);
	size_t list_size = list.head;
	uint8_t *list_buffer = list.buffer;
	assert(vrx_t2_sdlgpu_submit(&backend, &list));
	assert(list.head == list_size && list.buffer == list_buffer);
	assert(draws == 3 && vertex_binds == 3 && index_binds == 2 && uniforms == 3);
	assert(passes == 2 && pipeline_binds == 2 && backend.frame_index == 1 && uploads == 2);
	vrx_stream_fini(&stream);
	vrx_t2cmd_list_free(&list);
	return 0;
}
