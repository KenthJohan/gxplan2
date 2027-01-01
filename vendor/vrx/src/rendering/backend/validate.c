#include "internal.h"
#include <string.h>
#include "../attachment.h"
#include "../resources/transient.h"
#include "../resources/geometry.h"

/* Inheritance is legal only across equal texture AND sampler identities.
 * The previous count is zero at a pipeline or layout change. */
typedef struct {
	uint32_t previous, previous_count;
	uint32_t current, count, next;
} sampler_state_t;

static bool inherited(const vrx_device_t *device, const sampler_state_t *state, uint32_t end)
{
	if (end == state->next)
		return true;
	if (end > state->previous_count)
		return false;
	for (uint32_t i = state->next; i < end; ++i) {
		vrx_sampler_pair_t a = device->pair(device->context, state->previous, i);
		vrx_sampler_pair_t b = device->pair(device->context, state->current, i);
		if (a.texture != b.texture || a.sampler != b.sampler)
			return false;
	}
	return true;
}

/* Check the physical mapping against whole logical copy requests at this
 * point in the schedule. Never infer ownership from allocation bounds. */
static bool device_copy(const vrx_snapshot_t *s, vrx_t2cmd_copy_buffer_t cmd, uint32_t *next)
{
	const vrx_upload_plan_t *plan = s->uploads;
	vrx_buffer_slice_t       dst  = cmd.destination;
	vrx_buffer_slice_t       src  = {cmd.source, cmd.source_offset, dst.byte_size};
	if (!vrx_registry_transfer(s, src) || !vrx_registry_transfer(s, dst))
		return false;
	if (src.buffer.id == dst.buffer.id && src.byte_offset < dst.byte_offset + dst.byte_size &&
	    dst.byte_offset < src.byte_offset + src.byte_size)
		return false;
	uint32_t consumed = 0;
	while (consumed < dst.byte_size) {
		if (*next == plan->operation_count || plan->operations[*next].kind != VRX_WORK_COPY)
			return false;
		const vrx_scheduled_copy_t *c = &plan->operations[*next].copy;
		if ((!consumed && c->emitted_bytes != dst.byte_size) || (consumed && !c->join_previous) ||
		    c->source.buffer.id != src.buffer.id || c->destination.buffer.id != dst.buffer.id ||
		    c->source.byte_offset != src.byte_offset + consumed || c->destination.byte_offset != dst.byte_offset + consumed ||
		    c->source.byte_size != c->destination.byte_size || c->source.byte_size > dst.byte_size - consumed)
			return false;
		consumed += c->source.byte_size;
		++*next;
	}
	return true;
}

const char *vrx_validate_commands(const vrx_backend_t *backend, const vrx_t2cmd_list_t *list,
vrx_validated_frame_t *validated)
{
	if (!list || (list->head && !list->buffer) || list->head > list->capacity)
		return "Invalid VRX Tier 2 command list";
	const vrx_upload_plan_t *plan = backend->ring.uploads;
	if (!backend->ring.mapped_base || backend->ring.frame_index != backend->state->slot ||
	    !vrx_registry_active(backend->resources, list->ring, list->generation) ||
	    plan->state != VRX_FROZEN || list->plan_revision != plan->revision || list->staging_size != plan->used.staging)
		return "Stale VRX frame command list";
	vrx_pipeline_inputs_t inputs    = {0};
	vrx_owner_cache_t     owner     = {0};
	uint32_t              selection = 0, local = 0;
	vrx_validated_frame_t result = {.list = list, .slot = backend->state->slot};
	if (vrx_uploads_empty(plan)) {
		if (list->head)
			return "Nonempty VRX commands for culled graph";
		*validated = result;
		return NULL;
	}
	vrx_snapshot_t snapshot;
	vrx_registry_resolve(backend->resources, &snapshot);
	const vrx_device_t   *device   = &snapshot.device;
	const vrx_bindings_t *bindings = backend->state->bindings;
	sampler_state_t       samplers = {0};
	uint32_t              layout = 0, pipeline_id = 0, next_draw = 0, next_model = 0, next_indirect = 0;
	const uint8_t        *matrix = NULL;
	bool                  pass = false, pipeline = false, material = false, vertex = false, index = false;
	bool                  stored[VRX_TRANSIENT_LIMIT + 1] = {0};
	size_t                draws                           = 0;
	enum { OUTSIDE,
		UPLOADING,
		COPYING,
		COPIED } copy                                     = OUTSIDE;
	uint32_t                passes = 0, operation = 0;
	uint32_t                next_upload = 0, next_table = plan->producers.count;
	bool                    payload_table = false, index_table = false, instance_index_offset = false;
	vrx_t2cmd_bind_buffer_t vertex_binding = {0}, index_binding = {0};
	uint32_t                instance_index_base = 0;
	vrx_buffer_handle_t     records_binding     = {0};
	size_t                  cursor              = 0;
	while (cursor < list->head) {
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
			if (copy || pass)
				goto invalid;
			copy = next_upload < plan->used.count ? UPLOADING : COPYING;
			break;
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (copy != UPLOADING || !vrx_uploads_match(&backend->ring, &next_upload, cmd.source_generation,
			                         cmd.source_offset, cmd.destination))
				goto invalid;
			break;
		}
		case VRX_T2OP_COPY_BUFFER: {
			vrx_t2cmd_copy_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			uint32_t first = operation;
			if (copy != COPYING || !device_copy(&snapshot, cmd, &operation))
				goto invalid;
			result.buffers |= vrx_buffer_pin(cmd.source) | vrx_buffer_pin(cmd.destination.buffer);
			if (vrx_buffer_pin(cmd.destination.buffer))
				result.writes[cmd.destination.buffer.id & 255u] += operation - first;
			copy = COPIED;
			break;
		}
		case VRX_T2OP_END_COPY_PASS:
			if ((copy != UPLOADING && copy != COPIED) || next_upload != plan->used.count)
				goto invalid;
			copy = OUTSIDE;
			break;
		case VRX_T2OP_DISPATCH: {
			vrx_t2cmd_dispatch_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (pass || copy || next_upload != plan->used.count || operation == plan->operation_count ||
			    plan->operations[operation].kind != VRX_WORK_COMPUTE ||
			    !vrx_check_dispatch(&snapshot, &cmd, &plan->operations[operation].dispatch, &result.buffers, result.writes))
				goto invalid;
			unsigned i = vrx_binding_slot(cmd.pipeline.id);
			result.compute[i / 64] |= UINT64_C(1) << (i % 64);
			++operation;
			++result.dispatches;
			++result.uniform_count;
			break;
		}
		case VRX_T2OP_BEGIN_GRAPH_PASS:
		case VRX_T2OP_BEGIN_RENDER_PASS: {
			vrx_t2cmd_render_pass_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (pass || copy || next_upload != plan->used.count || passes == plan->render_count ||
			    (op.op == VRX_T2OP_BEGIN_GRAPH_PASS) != plan->graph ||
			    cmd.target > (plan->graph ? snapshot.transients->count : VRX_MAX_WINDOW_TARGETS - 1) ||
			    !vrx_color_actions(cmd.color, stored[cmd.target]))
				goto invalid;
			const vrx_color_attachment_t *expected;
			if (plan->graph) {
				if (operation == plan->operation_count || plan->operations[operation].kind != VRX_WORK_RENDER)
					goto invalid;
				vrx_t2cmd_graph_pass_t graph;
				memcpy(&graph, data, sizeof(graph));
				const vrx_scheduled_render_t *render = &plan->operations[operation++].render;
				if (render->continuation || graph.work != render->work || cmd.target != render->target)
					goto invalid;
				expected = &render->color;
			} else {
				if (cmd.target != plan->passes[passes].target)
					goto invalid;
				expected = &plan->passes[passes].color;
			}
			if (cmd.color.load != expected->load || cmd.color.store != expected->store ||
			    (cmd.color.load == VRX_CLEAR && memcmp(cmd.color.clear, expected->clear, sizeof(cmd.color.clear))))
				goto invalid;
			draws              = 0;
			stored[cmd.target] = cmd.color.store == VRX_STORE;
			if (plan->graph && cmd.target) {
				const vrx_transient_binding_t *b = snapshot.transients->bindings + cmd.target - 1;
				if (!b->native || !b->storage.height)
					goto invalid;
			} else {
				if (bindings && bindings->windowed && !bindings->windows[cmd.target].id)
					goto invalid;
				result.targets |= 1u << cmd.target;
			}
			pass = true;
			++passes;
			matrix   = NULL;
			pipeline = material = vertex = index = false;
			payload_table = index_table = instance_index_offset = false;
			break;
		}
		case VRX_T2OP_NEXT_GRAPH_GROUP:
		case VRX_T2OP_END_RENDER_PASS: {
			if (!pass || (material && !inherited(device, &samplers, samplers.count)))
				goto invalid;
			bool marker = op.op == VRX_T2OP_NEXT_GRAPH_GROUP;
			if (plan->graph) {
				const vrx_scheduled_render_t *render = &plan->operations[operation - 1].render;
				if (draws != render->draws || selection != render->selection_end || local)
					return "Invalid VRX render group draw or instance boundary";
				const vrx_operation_t *next      = plan->operations + operation;
				bool                   continues = operation < plan->operation_count && next->kind == VRX_WORK_RENDER && next->render.continuation;
				if (marker != continues)
					goto invalid;
				if (marker) {
					vrx_t2cmd_graph_group_t group;
					memcpy(&group, data, sizeof(group));
					if (group.work != next->render.work)
						goto invalid;
					++operation;
					draws = 0;
				}
			} else {
				const vrx_pass_boundary_t *end = plan->boundaries + passes - 1;
				if (marker || draws != end->draws || selection != end->selection_end || local)
					goto invalid;
			}
			pass = marker;
			break;
		}
		case VRX_T2OP_BIND_PIPELINE:
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || cmd.handle > UINT16_MAX || (material && !inherited(device, &samplers, samplers.count)))
				goto invalid;
			if (op.op == VRX_T2OP_BIND_PIPELINE) {
				if ((bindings && (cmd.handle >= VRX_BINDING_SLOTS || !vrx_pool_pinned(&bindings->pipelines, cmd.handle))) ||
				    !device->pipeline(device->context, cmd.handle, &inputs))
					return "Invalid VRX pipeline or material";
				if (bindings)
					result.pipelines[cmd.handle / 64] |= UINT64_C(1) << (cmd.handle % 64);
				pipeline_id = cmd.handle;
				pipeline    = true;
				owner       = (vrx_owner_cache_t){0};
				samplers    = (sampler_state_t){0};
				layout      = 0;
				matrix      = NULL;
				material = vertex = index = false;
				payload_table = index_table = instance_index_offset = false;
			} else {
				vrx_material_views_t views;
				if (!pipeline || (bindings && (cmd.handle >= VRX_BINDING_SLOTS || !vrx_pool_pinned(&bindings->materials, cmd.handle))) ||
				    !device->material(device->context, cmd.handle, &views))
					return "Invalid VRX pipeline or material";
				if (bindings)
					result.materials[cmd.handle / 64] |= UINT64_C(1) << (cmd.handle % 64);
				uint32_t count = views.count;
				if (inputs.stride && inputs.samplers != count)
					return "VRX material does not match pipeline";
				if (count && cmd.handle >= result.material_span)
					result.material_span = cmd.handle + 1;
				samplers = (sampler_state_t){samplers.current, samplers.count, cmd.handle, count, 0};
				material = true;
			}
			break;
		}
		case VRX_T2OP_BIND_SAMPLERS: {
			vrx_t2cmd_samplers_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !material || cmd.material != samplers.current ||
			    !cmd.count || cmd.first < samplers.next ||
			    cmd.first > samplers.count ||
			    cmd.count > samplers.count - cmd.first || !inherited(device, &samplers, cmd.first))
				goto invalid;
			samplers.next = cmd.first + cmd.count;
			for (uint32_t i = cmd.first; i < samplers.next; ++i) {
				vrx_sampler_pair_t pair = device->pair(device->context, samplers.current, i);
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
				if ((inputs.stride && inputs.stride != cmd.element_size) || !vrx_registry_binding(&snapshot, cmd.slice, cmd.element_size, VRX_BUFFER_VERTEX))
					return "Invalid VRX vertex buffer binding";
				vertex_binding = cmd;
				vertex         = true;
			} else {
				if (!vrx_registry_binding(&snapshot, cmd.slice, cmd.element_size, VRX_BUFFER_INDEX))
					return "Invalid VRX index buffer binding";
				index_binding = cmd;
				index         = true;
			}
			result.buffers |= vrx_buffer_pin(cmd.slice.buffer);
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			bool     instances = op.op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER;
			uint32_t slot      = cmd.buffer.id & 255u;
			bool     frame     = cmd.buffer.id == plan->buffers[VRX_FRAME_STORAGE].id;
			if (!pass || !pipeline || cmd.slot != (uint32_t)instances ||
			    (!instances && !frame && (!cmd.buffer.id || slot >= VRX_BUFFER_SLOTS || cmd.buffer.id != plan->tables[slot].handle.id || snapshot.buffers[slot].handle.id != cmd.buffer.id)))
				return "Invalid VRX storage buffer binding";
			if (instances) {
				if (!payload_table || index_table)
					goto invalid;
				if (!frame) {
					if (next_indirect >= plan->indirect_count || plan->indirect[next_indirect].draw != next_draw ||
					    !cmd.buffer.id || cmd.buffer.id != plan->indirect[next_indirect].records.buffer.id)
						return "Invalid VRX generated table binding";
					++result.generated_bindings;
				}
				records_binding = cmd.buffer;
				index_table     = true;
			} else {
				payload_table = true;
				index_table   = false;
				owner         = (vrx_owner_cache_t){.binding = cmd.buffer};
				if (!frame)
					result.buffers |= vrx_buffer_pin(cmd.buffer);
			}
			break;
		}
		case VRX_T2OP_PUSH_MODEL_MATRIX:
			if (!pass || !pipeline || (layout && layout != op.op))
				goto invalid;
			layout = op.op;
			++result.uniform_count;
			matrix = data + offsetof(vrx_t2cmd_model_matrix_t, matrix);
			break;
		case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET:
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET: {
			vrx_t2cmd_instance_index_offset_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			if (!pass || !index_table || (layout && layout != op.op))
				goto invalid;
			layout = op.op;
			++result.uniform_count;
			instance_index_offset = true;
			instance_index_base   = cmd.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED_RUN:
		case VRX_T2OP_DRAW_INDEXED_INDIRECT:
		case VRX_T2OP_DRAW_INDEXED:
		case VRX_T2OP_DRAW_ARRAY: {
			bool indexed  = op.op != VRX_T2OP_DRAW_ARRAY;
			bool run      = op.op == VRX_T2OP_DRAW_INDEXED_RUN;
			bool indirect = run || op.op == VRX_T2OP_DRAW_INDEXED_INDIRECT;
			if (indirect != (next_indirect < plan->indirect_count && plan->indirect[next_indirect].draw == next_draw))
				return "Invalid VRX draw strategy";
			vrx_t2cmd_draw_t          cmd;
			const vrx_buffer_slice_t *generated = NULL;
			if (indirect) {
				vrx_t2cmd_indirect_t fetch;
				memcpy(&fetch, data, sizeof fetch);
				const vrx_indirect_source_t *src  = &plan->indirect[next_indirect++];
				vrx_buffer_slice_t           b    = src->arguments;
				const vrx_capabilities_t    *caps = &backend->state->caps;
				if (!caps->max_indirect_draws || b.buffer.id != fetch.buffer.id || !vrx_registry_indirect(&snapshot, b))
					return "Invalid VRX indirect binding";
				if (run) {
					vrx_t2cmd_run_t list;
					memcpy(&list, data, sizeof list);
					if (!src->records.buffer.id || !src->mode || list.mode != src->mode || !list.capacity ||
					    list.stride != sizeof(vrx_indexed_arguments_t) || list.count_offset != b.byte_offset ||
					    fetch.offset != (uint64_t)b.byte_offset + 8 || b.byte_size != 8 + (uint64_t)list.capacity * list.stride)
						return "Invalid VRX indirect run";
					if (!caps->indirect_first_instance || (list.mode != VRX_INDIRECT_INDIVIDUAL && list.capacity > caps->max_indirect_draws) ||
					    (list.mode == VRX_INDIRECT_COUNTED && !caps->indirect_count))
						return "Unsupported VRX indirect run";
				} else if (b.byte_offset != fetch.offset || b.byte_size != sizeof(vrx_indexed_arguments_t))
					return "Invalid VRX single indirect binding";
				result.buffers |= vrx_buffer_pin(b.buffer);
				if (src->records.buffer.id) {
					/* Device words are not readable yet. Validate the entire
					 * authorized envelope and its guard, never a CPU mirror. */
					if (next_draw >= plan->draw_count)
						goto invalid;
					generated = &src->records;
					cmd       = (vrx_t2cmd_draw_t){op.op, plan->draws[next_draw].geometry.count, plan->draws[next_draw].instances};
				} else {
					vrx_indexed_arguments_t args;
					memcpy(&args, plan->writers[VRX_FRAME_STORAGE] + (src->source - plan->source_base[VRX_FRAME_STORAGE]), sizeof args);
					if (args.first_index || args.vertex_offset || args.first_instance)
						return "Invalid VRX indirect address";
					cmd = (vrx_t2cmd_draw_t){op.op, args.index_count, args.instance_count};
				}
			} else
				memcpy(&cmd, data, sizeof(cmd));
			if ((!!inputs.instances.id != (indexed)) || !pass || !pipeline || !material || !vertex ||
			    (indexed ?
			     (!index || !payload_table || !index_table || !instance_index_offset) :
			     !matrix))
				goto invalid;
			vrx_t2cmd_bind_buffer_t binding = indexed ? index_binding : vertex_binding;
			if (!inherited(device, &samplers, samplers.count))
				goto invalid;
			samplers.next = samplers.count;
			++draws;
			if (!cmd.count || !cmd.instance_count || cmd.instance_count > snapshot.device.max_instances || cmd.count > binding.slice.byte_size / binding.element_size)
				return "Invalid VRX draw count";
			if (plan->check_draws) {
				if (next_draw == plan->draw_count)
					goto invalid;
				const vrx_frozen_draw_t *expected = plan->draws + next_draw++;
				vrx_geometry_t           actual   = {.vertices = vertex_binding.slice, .vertex_stride = vertex_binding.element_size, .count = cmd.count};
				if (indexed) {
					actual.indices      = index_binding.slice;
					actual.index_format = index_binding.element_size;
				}
				if (pipeline_id != expected->pipeline || samplers.current != expected->material ||
				    cmd.instance_count != expected->instances || vrx_compare_geometry(&actual, &expected->geometry))
					return plan->graph ? "Invalid VRX graph draw selection" : "Invalid VRX window draw selection";
				if (op.op == VRX_T2OP_DRAW_ARRAY) {
					/* Consume a recorded model per draw, even when T2 reuses a push. */
					if (next_model == plan->model_count || memcmp(matrix, plan->models[next_model], sizeof(*plan->models)))
						return plan->graph ? "Invalid VRX graph array model matrix" : "Invalid VRX window array model matrix";
					++next_model;
				}
			}
			if (generated) {
				if (selection == plan->selection_count || local || records_binding.id != generated->buffer.id ||
				    !vrx_registry_records(&snapshot, *generated) ||
				    generated->byte_offset != (uint64_t)instance_index_base * sizeof(vrx_instance_record_t) ||
				    generated->byte_size != (uint64_t)cmd.instance_count * sizeof(vrx_instance_record_t))
					return "Invalid VRX generated index range";
				const vrx_selection_t *input = plan->selections + selection++;
				if (!vrx_resolve_owner(plan, inputs.instances, input->owner, &owner) ||
				    input->first != owner.start || input->count != cmd.instance_count || input->count > (owner.end - owner.start) / inputs.instances.stride ||
				    input->logical != (layout == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET))
					return "Invalid VRX generated payload selection";
				result.buffers |= vrx_buffer_pin(generated->buffer);
			} else if (indexed) {
				if (records_binding.id != plan->buffers[VRX_FRAME_STORAGE].id)
					goto invalid;
				/* Each CPU indexed draw consumes its own compiler reservation.
				 * Storage offsets cannot address the independent CPU mapping. */
				if (next_table == plan->used.count)
					return "Missing VRX instance-index table";
				const vrx_upload_request_t *table = &plan->requests[next_table++];
				if (table->arena != VRX_FRAME_STORAGE ||
				    table->destination_offset != (uint64_t)instance_index_base * sizeof(vrx_instance_record_t) ||
				    table->bytes != (uint64_t)cmd.instance_count * sizeof(vrx_instance_record_t))
					return "Invalid VRX instance-index range";
				const vrx_instance_record_t *records = (const void *)vrx_record_address(&backend->ring, table->source_offset);
				for (uint32_t i = 0; i < cmd.instance_count; ++i) {
					if (selection == plan->selection_count)
						goto invalid;
					const vrx_selection_t       *input  = plan->selections + selection;
					const vrx_instance_record_t *record = records + i;
					if (!vrx_instance_range(plan, inputs.instances, input->owner, record->byte_offset, &owner))
						return "Invalid VRX instance ownership or layout";
					/* The compiler proved this entire progression fits in one
					 * request. Reconstruct it from the frozen input, even when
					 * the hardware draw begins partway through that input. */
					if (record->byte_offset != input->first + local * inputs.instances.stride ||
					    input->logical != (layout == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET) ||
					    record->sequence != (input->logical ? input->sequence : 0) ||
					    record->local_id != (input->logical ? local : 0) || record->reserved)
						return "Invalid VRX instance selection";
					if (++local == input->count) {
						++selection;
						local = 0;
					}
				}
			}
			instance_index_offset = false;
			break;
		}
		default:
			goto invalid;
		}
	}
	if (pass || copy || passes != plan->render_count || selection != plan->selection_count ||
	    next_indirect != plan->indirect_count || next_draw != plan->draw_count || next_model != plan->model_count || operation != plan->operation_count ||
	    next_upload != plan->used.count || next_table != plan->used.count)
		goto invalid;
	result.renders = passes != 0;
	*validated     = result;
	return NULL;
invalid:
	return "Invalid VRX Tier 2 command list";
}
