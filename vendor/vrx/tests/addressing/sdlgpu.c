#include "addressing.h"
#include "../../src/rendering/backend/sdlgpu/internal.h"

extern __typeof__(vrx_t2_sdlgpu_replay) vrx_first_index_sdlgpu_replay;

typedef struct {
	IndexTrace    *trace;
	IndexBindings  bindings;
	SDL_GPUBuffer *vertices, *indices, *resident, *storage;
	const uint8_t *staging;
	bool           tables[2];
} Capture;

void capture_indices(const vrx_backend_t *b, const vrx_validated_frame_t *frame, Device d, bool first_index, IndexTrace *trace)
{
	Capture state = {
	.trace    = trace,
	.vertices = vrx_registry_native(b->resources, d.vertices),
	.indices  = vrx_registry_frame(b->resources, VRX_FRAME_INDEX),
	.resident = vrx_registry_native(b->resources, d.indices),
	.storage  = vrx_registry_frame(b->resources, VRX_FRAME_STORAGE),
	.staging  = b->ring.mapped_base,
	};
	SDL_GPUTexture *target = (SDL_GPUTexture *)&gpu;
	CHECK(frame->slot == 0 && frame->targets == 1);
	CHECK((first_index ? vrx_first_index_sdlgpu_replay : vrx_t2_sdlgpu_replay)(b, (SDL_GPUCommandBuffer *)&state, &target, frame));
}

SDL_GPUCopyPass *SDLCALL SDL_BeginGPUCopyPass(SDL_GPUCommandBuffer *cmd)
{
	return (SDL_GPUCopyPass *)cmd;
}

void SDLCALL SDL_UploadToGPUBuffer(SDL_GPUCopyPass *pass, const SDL_GPUTransferBufferLocation *src,
const SDL_GPUBufferRegion *dst, bool cycle)
{
	Capture *c = (Capture *)pass;
	CHECK(!cycle && (const void *)src->transfer_buffer == c->staging);
	CHECK(dst->buffer == c->indices || dst->buffer == c->storage);
	index_upload(c->trace, dst->buffer == c->indices, c->staging, src->offset, dst->offset, dst->size);
}

void SDLCALL SDL_EndGPUCopyPass(SDL_GPUCopyPass *pass) { CHECK(pass); }

SDL_GPURenderPass *SDLCALL SDL_BeginGPURenderPass(SDL_GPUCommandBuffer *cmd, const SDL_GPUColorTargetInfo *color,
Uint32 count, const SDL_GPUDepthStencilTargetInfo *depth)
{
	CHECK(count == 1 && color->texture == (SDL_GPUTexture *)&gpu && !depth);
	return (SDL_GPURenderPass *)cmd;
}

void SDLCALL SDL_EndGPURenderPass(SDL_GPURenderPass *pass) { CHECK(pass); }

void SDLCALL SDL_BindGPUGraphicsPipeline(SDL_GPURenderPass *pass, SDL_GPUGraphicsPipeline *pipeline)
{
	CHECK(pass && pipeline == (SDL_GPUGraphicsPipeline *)&gpu);
}

void SDLCALL SDL_BindGPUVertexBuffers(SDL_GPURenderPass *pass, Uint32 slot, const SDL_GPUBufferBinding *buffers, Uint32 count)
{
	Capture *c = (Capture *)pass;
	CHECK(!slot && count == 1 && buffers->buffer == c->vertices);
	c->bindings.vertex_offset = buffers->offset;
}

void SDLCALL SDL_BindGPUVertexStorageBuffers(SDL_GPURenderPass *pass, Uint32 slot, SDL_GPUBuffer *const *buffers, Uint32 count)
{
	Capture *c = (Capture *)pass;
	CHECK(slot < 2 && count == 1 && *buffers == c->storage);
	c->tables[slot] = true;
}

void SDLCALL SDL_PushGPUVertexUniformData(SDL_GPUCommandBuffer *cmd, Uint32 slot, const void *data, Uint32 length)
{
	Capture *c = (Capture *)cmd;
	CHECK(!slot && length == sizeof c->bindings.base && c->tables[0] && c->tables[1]);
	memcpy(&c->bindings.base, data, length);
}

void SDLCALL SDL_BindGPUIndexBuffer(SDL_GPURenderPass *pass, const SDL_GPUBufferBinding *bind, SDL_GPUIndexElementSize size)
{
	Capture *c = (Capture *)pass;
	CHECK(bind->buffer == c->indices || bind->buffer == c->resident);
	CHECK(size == SDL_GPU_INDEXELEMENTSIZE_16BIT || size == SDL_GPU_INDEXELEMENTSIZE_32BIT);
	c->bindings.resident     = bind->buffer == c->resident;
	c->bindings.width        = size == SDL_GPU_INDEXELEMENTSIZE_16BIT ? 2 : 4;
	c->bindings.index_offset = bind->offset;
	++c->trace->binds;
}

void SDLCALL SDL_DrawGPUIndexedPrimitives(SDL_GPURenderPass *pass, Uint32 count, Uint32 instances, Uint32 first, Sint32 vertex, Uint32 base)
{
	Capture *c = (Capture *)pass;
	index_direct(c->trace, c->bindings, (vrx_indexed_arguments_t){count, instances, first, vertex, base});
}

void SDLCALL SDL_DrawGPUIndexedPrimitivesIndirect(SDL_GPURenderPass *pass, SDL_GPUBuffer *args, Uint32 offset, Uint32 count)
{
	Capture *c = (Capture *)pass;
	CHECK(args == c->storage && count == 1);
	index_indirect(c->trace, c->bindings, offset);
}
