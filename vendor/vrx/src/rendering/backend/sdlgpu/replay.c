#include "internal.h"
#include "../../resources/transient.h"
#include <string.h>
#ifdef VRX_TEST_FIRST_INDEX
#include "../first_index.h"
#endif

static bool execute_op(const vrx_backend_t *backend, SDL_GPUCommandBuffer *commands,
SDL_GPUTexture *const *targets, size_t *cursor, const vrx_validated_frame_t *frame, SDL_GPURenderPass **pass, vrx_t2op_t op,
const uint8_t *data, uint32_t first_index)
{
	const vrx_sdlgpu_views_t *views = &((const vrx_sdlgpu_state_t *)backend->state)->views;
	switch (op) {
	case VRX_T2OP_NEXT_GRAPH_GROUP:
		/* Only the shared validator consumes logical boundaries. */
		break;
	case VRX_T2OP_BEGIN_GRAPH_PASS:
	case VRX_T2OP_BEGIN_RENDER_PASS: {
		vrx_t2cmd_render_pass_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUColorTargetInfo target = {0};
		if (op == VRX_T2OP_BEGIN_GRAPH_PASS && cmd.target) {
			const vrx_transient_frame_t *f = vrx_registry_transients(backend->resources, backend->ring.frame_index);
			target.texture                 = f->bindings[cmd.target - 1].native;
		} else {
			target.texture = targets[cmd.target];
			if (!target.texture) {
				*cursor = vrx_skip_pass(frame->list, *cursor);
				return true;
			}
		}
		target.clear_color = (SDL_FColor){cmd.color.clear[0], cmd.color.clear[1], cmd.color.clear[2], cmd.color.clear[3]};
		target.load_op     = cmd.color.load == VRX_CLEAR ? SDL_GPU_LOADOP_CLEAR :
		                     cmd.color.load == VRX_LOAD  ? SDL_GPU_LOADOP_LOAD :
		                                                   SDL_GPU_LOADOP_DONT_CARE;
		target.store_op    = cmd.color.store == VRX_STORE ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
		*pass              = SDL_BeginGPURenderPass(commands, &target, 1, NULL);
		return *pass != NULL;
	}
	case VRX_T2OP_END_RENDER_PASS:
		SDL_EndGPURenderPass(*pass);
		*pass = NULL;
		break;
	case VRX_T2OP_BIND_PIPELINE: {
		vrx_t2cmd_bind_handle_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_BindGPUGraphicsPipeline(*pass, views->pipelines[cmd.handle].pipeline);
		break;
	}
	case VRX_T2OP_BIND_MATERIAL:
		/* Logical selection was validated. Only explicit ranges bind SDL pairs. */
		break;
	case VRX_T2OP_BIND_SAMPLERS: {
		vrx_t2cmd_samplers_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_BindGPUFragmentSamplers(*pass, cmd.first, views->materials[cmd.material].fragment_samplers + cmd.first, cmd.count);
		break;
	}
	case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
	case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
		vrx_t2cmd_bind_storage_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUBuffer *buffer = vrx_registry_native(backend->resources, cmd.buffer);
		SDL_BindGPUVertexStorageBuffers(*pass, cmd.slot, &buffer, 1);
		break;
	}
	case VRX_T2OP_BIND_VERTEX_BUFFER: {
		vrx_t2cmd_bind_buffer_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUBufferBinding binding = {vrx_registry_native(backend->resources, cmd.slice.buffer), cmd.slice.byte_offset};
		SDL_BindGPUVertexBuffers(*pass, 0, &binding, 1);
		break;
	}
	case VRX_T2OP_BIND_INDEX_BUFFER: {
		vrx_t2cmd_bind_buffer_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_GPUBufferBinding binding = {vrx_registry_native(backend->resources, cmd.slice.buffer), cmd.slice.byte_offset};
		SDL_BindGPUIndexBuffer(*pass, &binding, cmd.element_size == VRX_INDEX_U16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
		break;
	}
	case VRX_T2OP_PUSH_MODEL_MATRIX: {
		vrx_t2cmd_model_matrix_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_PushGPUVertexUniformData(commands, 0, cmd.matrix, sizeof(cmd.matrix));
		break;
	}
	case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET:
	case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
		vrx_t2cmd_instance_index_offset_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_PushGPUVertexUniformData(commands, 0, &cmd.index, sizeof(cmd.index));
		break;
	}
	case VRX_T2OP_DRAW_INDEXED_RUN: {
		vrx_t2cmd_run_t run;
		memcpy(&run, data, sizeof run);
		SDL_GPUBuffer *args = vrx_registry_native(backend->resources, run.fetch.buffer);
		if (run.mode == VRX_INDIRECT_FIXED)
			SDL_DrawGPUIndexedPrimitivesIndirect(*pass, args, run.fetch.offset, run.capacity);
		else
			for (uint32_t i = 0; i < run.capacity; ++i)
				SDL_DrawGPUIndexedPrimitivesIndirect(*pass, args, run.fetch.offset + i * run.stride, 1);
		break;
	}
	case VRX_T2OP_DRAW_INDEXED_INDIRECT: {
		vrx_t2cmd_indirect_t fetch;
		memcpy(&fetch, data, sizeof fetch);
		SDL_DrawGPUIndexedPrimitivesIndirect(*pass, vrx_registry_native(backend->resources, fetch.buffer), fetch.offset, 1);
		break;
	}
	case VRX_T2OP_DRAW_INDEXED: {
		vrx_t2cmd_draw_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_DrawGPUIndexedPrimitives(*pass, cmd.count, cmd.instance_count, first_index, 0, 0);
		break;
	}
	case VRX_T2OP_DRAW_ARRAY: {
		vrx_t2cmd_draw_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		SDL_DrawGPUPrimitives(*pass, cmd.count, cmd.instance_count, 0, 0);
		break;
	}
	case VRX_T2OP_DISPATCH: {
		vrx_t2cmd_dispatch_t cmd;
		memcpy(&cmd, data, sizeof(cmd));
		const vrx_compute_registry_t        *c = &backend->state->compute;
		unsigned                             i = vrx_binding_slot(cmd.pipeline.id);
		SDL_GPUBuffer                       *inputs[VRX_COMPUTE_BINDINGS];
		SDL_GPUStorageBufferReadWriteBinding outputs[VRX_COMPUTE_BINDINGS];
		for (unsigned j = 0; j < c->reads[i]; ++j)
			inputs[j] = vrx_registry_native(backend->resources, cmd.buffers[j].buffer);
		for (unsigned j = 0; j < c->writes[i]; ++j)
			outputs[j] = (SDL_GPUStorageBufferReadWriteBinding){.buffer = vrx_registry_native(backend->resources, cmd.buffers[c->reads[i] + j].buffer), .cycle = false};
		/* A pass boundary establishes SDL's storage transitions even between
		 * two consecutive dispatches to the same allocation. */
		SDL_GPUComputePass *compute = SDL_BeginGPUComputePass(commands, NULL, 0, outputs, c->writes[i]);
		if (!compute)
			return false;
		SDL_BindGPUComputePipeline(compute, vrx_pool_native(&c->pool, cmd.pipeline.id));
		if (c->reads[i])
			SDL_BindGPUComputeStorageBuffers(compute, 0, inputs, c->reads[i]);
		vrx_compute_ranges_t ranges = vrx_compute_ranges(&cmd);
		SDL_PushGPUComputeUniformData(commands, 0, &ranges, sizeof(ranges));
		SDL_DispatchGPUCompute(compute, cmd.groups[0], cmd.groups[1], cmd.groups[2]);
		SDL_EndGPUComputePass(compute);
		break;
	}
	case VRX_T2OP_BEGIN_COPY_PASS:
	case VRX_T2OP_COPY_BUFFER:
	case VRX_T2OP_UPLOAD_BUFFER:
	case VRX_T2OP_END_COPY_PASS:
		break;
	}
	return true;
}

bool vrx_t2_sdlgpu_replay(const vrx_backend_t *backend, SDL_GPUCommandBuffer *commands,
SDL_GPUTexture *const *targets, const vrx_validated_frame_t *frame)
{
#ifdef VRX_TEST_FIRST_INDEX
	vrx_index_state_t index = {0};
#endif
	SDL_GPURenderPass      *pass   = NULL;
	SDL_GPUCopyPass        *copy   = NULL;
	const vrx_t2cmd_list_t *list   = frame->list;
	size_t                  cursor = 0;
	while (cursor < list->head) {
		vrx_t2cmd_op_t op;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		size_t         size = vrx_t2_op_size(op.op);
		const uint8_t *data = list->buffer + cursor;
		cursor += size;
		uint32_t first_index = 0;
#ifdef VRX_TEST_FIRST_INDEX
		if (op.op == VRX_T2OP_BIND_INDEX_BUFFER) {
			memcpy(&index.selected, data, sizeof index.selected);
			continue;
		}
		if (vrx_index_change(&index, op.op, &first_index)) {
			SDL_GPUBufferBinding binding = {vrx_registry_native(backend->resources, index.buffer), index.offset};
			SDL_BindGPUIndexBuffer(pass, &binding, index.width == VRX_INDEX_U16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
		}
#endif
		switch (op.op) {
		case VRX_T2OP_BEGIN_COPY_PASS:
			copy = SDL_BeginGPUCopyPass(commands);
			if (!copy)
				return false;
			break;
		case VRX_T2OP_COPY_BUFFER: {
			vrx_t2cmd_copy_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			SDL_GPUBufferLocation src = {vrx_registry_native(backend->resources, cmd.source), cmd.source_offset};
			SDL_GPUBufferLocation dst = {vrx_registry_native(backend->resources, cmd.destination.buffer), cmd.destination.byte_offset};
			/* SDL orders copy passes on this command buffer. Cycling the
			 * destination would discard the preserved bytes. */
			SDL_CopyGPUBufferToBuffer(copy, &src, &dst, cmd.destination.byte_size, false);
			break;
		}
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			SDL_GPUTransferBufferLocation source = {((const vrx_sdlgpu_state_t *)backend->state)->transfers[frame->slot], cmd.source_offset};
			SDL_GPUBufferRegion           dest   = {vrx_registry_native(backend->resources, cmd.destination.buffer), cmd.destination.byte_offset, cmd.destination.byte_size};
			SDL_UploadToGPUBuffer(copy, &source, &dest, false);
			break;
		}
		case VRX_T2OP_END_COPY_PASS:
			SDL_EndGPUCopyPass(copy);
			copy = NULL;
			break;
		default:
			if (!execute_op(backend, commands, targets, &cursor, frame, &pass, (vrx_t2op_t)op.op, data, first_index))
				return false;
			break;
		}
	}
	return true;
}
