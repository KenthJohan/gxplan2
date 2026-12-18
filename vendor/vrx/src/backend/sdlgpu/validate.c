#include "internal.h"
#ifdef VRX_BENCH_VALIDATION
#include <SDL3/SDL_timer.h>
#endif
#include <string.h>
#include "../../attachment.h"

/* A delta may reuse a slot only when both objects match the last
 * established material. Explicit ranges are ordered and disjoint. */
typedef struct {
	const vrx_sdlgpu_material_t *previous, *current;
	uint32_t                     next;
} sampler_state_t;

static bool inherited(const sampler_state_t *state, uint32_t end)
{
	if (end == state->next)
		return true;
	if (!state->previous || end > state->previous->fragment_sampler_count)
		return false;
	for (uint32_t i = state->next; i < end; ++i) {
		SDL_GPUTextureSamplerBinding a = state->previous->fragment_samplers[i], b = state->current->fragment_samplers[i];
		if (a.texture != b.texture || a.sampler != b.sampler)
			return false;
	}
	return true;
}

const char *vrx_validate_commands(const vrx_t2_sdlgpu_t *backend, const vrx_t2cmd_list_t *list,
vrx_validated_frame_t *validated)
{
	if (!list || !list->buffer || !list->head || list->head > list->capacity)
		return "Invalid VRX Tier 2 command list";
	const vrx_upload_plan_t *plan = backend->ring.uploads;
	if (!backend->ring.mapped_base || backend->ring.frame_index != backend->state->slot ||
	    !vrx_registry_active(backend->resources, list->ring, list->generation) ||
	    plan->state != VRX_FROZEN || list->plan_revision != plan->revision || list->staging_size != plan->used.staging)
		return "Stale VRX frame command list";
	vrx_snapshot_t snapshot;
	vrx_registry_resolve(backend->resources, &snapshot);
	sampler_state_t         samplers = {0};
	uint32_t                layout   = 0;
	bool                    pass = false, begun = false, pipeline = false, material = false, vertex = false, matrix = false, index = false;
	bool                    copy = false, copied = false, stored = false;
	uint32_t                next_upload = 0, next_table = plan->producers.count;
	bool                    transform_table = false, index_table = false, instance_index_offset = false;
	vrx_t2cmd_bind_buffer_t vertex_binding = {0}, index_binding = {0};
	uint32_t                instance_index_base = 0;
	size_t                  cursor              = 0;
#ifdef VRX_BENCH_VALIDATION
	vrx_validation_cost = (vrx_validation_cost_t){0};
#endif
	while (cursor < list->head) {
#ifdef VRX_BENCH_VALIDATION
		uint64_t start = SDL_GetTicksNS();
#endif
		vrx_t2cmd_op_t op;
		if (list->head - cursor < sizeof(op))
			goto invalid;
		memcpy(&op, list->buffer + cursor, sizeof(op));
		size_t size = vrx_t2_op_size(op.op);
		if (!size || size > list->head - cursor)
			goto invalid;
		const uint8_t *data = list->buffer + cursor;
		cursor += size;
		switch (op.op) {
		case VRX_T2OP_BEGIN_COPY_PASS:
			if (copy || copied || pass || begun || !plan->used.count)
				goto invalid;
			copy = true;
			break;
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!copy || !vrx_uploads_match(&backend->ring, &next_upload, cmd.source_generation,
			             cmd.source_offset, cmd.destination))
				goto invalid;
			break;
		}
		case VRX_T2OP_END_COPY_PASS:
			if (!copy || next_upload != plan->used.count)
				goto invalid;
			copy   = false;
			copied = true;
			break;
		case VRX_T2OP_BEGIN_RENDER_PASS: {
			vrx_t2cmd_render_pass_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (pass || copy || (plan->used.count && !copied) || !vrx_color_valid(cmd.color, stored))
				goto invalid;
			stored = cmd.color.store == VRX_STORE;
			pass = begun = true;
			pipeline = material = vertex = matrix = index = false;
			transform_table = index_table = instance_index_offset = false;
			break;
		}
		case VRX_T2OP_END_RENDER_PASS:
			if (!pass)
				goto invalid;
			pass = false;
			break;
		case VRX_T2OP_BIND_PIPELINE:
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass)
				goto invalid;
			if (op.op == VRX_T2OP_BIND_PIPELINE) {
				if (!backend->pipelines || cmd.handle >= backend->pipeline_count ||
				    (backend->state->bindings && !vrx_pool_pinned(&backend->state->bindings->pipelines, cmd.handle)) || !backend->pipelines[cmd.handle])
					return "Invalid VRX pipeline or material";
				pipeline = true;
				samplers = (sampler_state_t){0};
				layout   = 0;
				material = vertex = matrix = index = false;
				transform_table = index_table = instance_index_offset = false;
			} else {
				if (!pipeline || !backend->materials || cmd.handle >= backend->material_count ||
				    (backend->state->bindings && !vrx_pool_pinned(&backend->state->bindings->materials, cmd.handle)) ||
				    (backend->materials[cmd.handle].fragment_sampler_count && !backend->materials[cmd.handle].fragment_samplers))
					return "Invalid VRX pipeline or material";
				if (material && !inherited(&samplers, samplers.current->fragment_sampler_count))
					goto invalid;
				samplers = (sampler_state_t){samplers.current, &backend->materials[cmd.handle], 0};
				material = true;
			}
			break;
		}
		case VRX_T2OP_BIND_SAMPLERS: {
			vrx_t2cmd_samplers_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !material || cmd.material >= backend->material_count || &backend->materials[cmd.material] != samplers.current ||
			    !cmd.count || cmd.first < samplers.next ||
			    cmd.first > samplers.current->fragment_sampler_count ||
			    cmd.count > samplers.current->fragment_sampler_count - cmd.first || !inherited(&samplers, cmd.first))
				goto invalid;
			samplers.next = cmd.first + cmd.count;
			for (uint32_t i = cmd.first; i < samplers.next; ++i) {
				SDL_GPUTextureSamplerBinding pair = samplers.current->fragment_samplers[i];
				if (!pair.texture || !pair.sampler)
					goto invalid;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER: {
			vrx_t2cmd_bind_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !pipeline)
				goto invalid;
			if (op.op == VRX_T2OP_BIND_VERTEX_BUFFER) {
				if (!vrx_registry_binding(&snapshot, cmd.slice, cmd.element_size, VRX_BUFFER_VERTEX))
					return "Invalid VRX vertex buffer binding";
				vertex_binding = cmd;
				vertex         = true;
			} else {
				if (!vrx_registry_binding(&snapshot, cmd.slice, cmd.element_size, VRX_BUFFER_INDEX))
					return "Invalid VRX index buffer binding";
				index_binding = cmd;
				index         = true;
			}
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			bool instances = op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER;
			if (!pass || !pipeline || cmd.buffer.id != plan->buffers[VRX_FRAME_STORAGE].id ||
			    cmd.slot != (uint32_t)instances)
				return "Invalid VRX storage buffer binding";
			if (instances)
				index_table = true;
			else
				transform_table = true;
			break;
		}
		case VRX_T2OP_PUSH_MODEL_MATRIX:
			if (!pass || !pipeline || (layout && layout != op.op))
				goto invalid;
			layout = op.op;
			matrix = true;
			break;
		case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET:
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
			vrx_t2cmd_instance_index_offset_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !index_table || (layout && layout != op.op))
				goto invalid;
			layout                = op.op;
			instance_index_offset = true;
			instance_index_base   = cmd.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED:
		case VRX_T2OP_DRAW_ARRAY: {
			vrx_t2cmd_draw_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !pipeline || !material || !vertex ||
			    (op.op == VRX_T2OP_DRAW_INDEXED ?
			     (!index || !transform_table || !index_table || !instance_index_offset) :
			     !matrix))
				goto invalid;
			vrx_t2cmd_bind_buffer_t binding = op.op == VRX_T2OP_DRAW_INDEXED ? index_binding : vertex_binding;
			if (!inherited(&samplers, samplers.current->fragment_sampler_count))
				goto invalid;
			samplers.next = samplers.current->fragment_sampler_count;
			if (!cmd.count || !cmd.instance_count || cmd.instance_count > snapshot.device.max_instances || cmd.count > binding.slice.byte_size / binding.element_size)
				return "Invalid VRX draw count";
			if (op.op == VRX_T2OP_DRAW_INDEXED) {
				/* Each indexed draw consumes its own compiler reservation.
				 * Storage offsets cannot address the independent CPU mapping. */
				if (next_table == plan->used.count)
					return "Missing VRX instance-index table";
				const vrx_upload_request_t *table = &plan->requests[next_table++];
				if (table->arena != VRX_FRAME_STORAGE ||
				    table->destination_offset != (uint64_t)instance_index_base * sizeof(vrx_instance_record_t) ||
				    table->bytes != (uint64_t)cmd.instance_count * sizeof(vrx_instance_record_t))
					return "Invalid VRX instance-index range";
				const vrx_instance_record_t *indices = (const vrx_instance_record_t *)(backend->ring.mapped_base + table->source_offset);
				for (uint32_t i = 0; i < cmd.instance_count; ++i) {
					if (indices[i].reserved || (layout == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET && (indices[i].sequence || indices[i].local_id)))
						goto invalid;
					if (!vrx_transforms_valid(&backend->transforms, indices[i].index, 1))
						return "Invalid VRX transform index in instance list";
				}
			}
			instance_index_offset = false;
			break;
		}
		default:
			goto invalid;
		}
#ifdef VRX_BENCH_VALIDATION
		uint64_t elapsed = SDL_GetTicksNS() - start;
		unsigned group   = op.op == VRX_T2OP_UPLOAD_BUFFER ? UPLOAD_COST : op.op <= VRX_T2OP_END_RENDER_PASS ? PASS_COST :
		                                                                   op.op >= VRX_T2OP_DRAW_INDEXED    ? DRAW_COST :
		                                                                                                       BIND_COST;
		vrx_validation_cost.ns[group] += elapsed;
		vrx_validation_cost.count[group]++;
#endif
	}
	if (pass || copy || !begun || (plan->used.count && !copied) || next_table != plan->used.count)
		goto invalid;
	*validated = (vrx_validated_frame_t){list, backend->state->slot};
	return NULL;
invalid:
	return "Invalid VRX Tier 2 command list";
}
