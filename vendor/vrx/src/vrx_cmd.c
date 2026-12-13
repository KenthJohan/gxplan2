#include "vrx_cmd_internal.h"
#include <stdlib.h>
#include <string.h>

bool vrx_commands_init(vrx_commands_t *list, size_t max_commands, size_t max_uniform_bytes)
{
	if (!list)
		return false;
	memset(list, 0, sizeof(*list));
	if (!max_commands || max_commands > SIZE_MAX / sizeof(*list->commands))
		return false;
	list->commands = calloc(max_commands, sizeof(*list->commands));
	if (max_uniform_bytes)
		list->data = malloc(max_uniform_bytes);
	if (!list->commands || (max_uniform_bytes && !list->data)) {
		vrx_commands_fini(list);
		return false;
	}
	list->capacity = max_commands;
	list->data_capacity = max_uniform_bytes;
	return true;
}

bool vrx_commands_reset(vrx_commands_t *list, const vrx_gring_allocator_t *ring)
{
	if (!list || !list->commands || !ring || !ring->mapped_base || !ring->generation)
		return false;
	list->count = 0;
	list->data_size = 0;
	list->ring = ring;
	list->generation = ring->generation;
	return true;
}

bool vrx_commands_append_range(vrx_commands_t *list, const vrx_commands_t *source,
    size_t source_start, size_t count, size_t data_start, size_t data_size)
{
	if (!list || !source || list == source || !list->commands || !source->commands ||
	    !list->ring || list->ring != source->ring || !list->ring->mapped_base ||
	    list->generation != list->ring->generation || source->generation != list->generation ||
	    list->count > list->capacity || source->count > source->capacity ||
	    source_start > source->count || count > source->count - source_start ||
	    count > list->capacity - list->count ||
	    list->data_size > list->data_capacity || source->data_size > source->data_capacity ||
	    data_start > source->data_size || data_size > source->data_size - data_start ||
	    data_size > list->data_capacity - list->data_size ||
	    (data_size && (!source->data || !list->data)))
		return false;
	for (size_t i = 0; i < count; ++i) {
		const vrx_recorded_command_t *cmd = &source->commands[source_start + i];
		if (cmd->op == VRX_CMD_UNIFORM &&
		    (cmd->value.uniform.offset < data_start ||
		    cmd->value.uniform.offset - data_start > data_size ||
		    cmd->value.uniform.size > data_size - (cmd->value.uniform.offset - data_start)))
			return false;
	}
	size_t start = list->count;
	memcpy(list->commands + start, source->commands + source_start, count * sizeof(*list->commands));
	if (data_size)
		memcpy(list->data + list->data_size, source->data + data_start, data_size);
	for (size_t i = 0; i < count; ++i)
		if (list->commands[start + i].op == VRX_CMD_UNIFORM)
			list->commands[start + i].value.uniform.offset =
			    list->commands[start + i].value.uniform.offset - data_start + list->data_size;
	list->count += count;
	list->data_size += data_size;
	return true;
}

bool vrx_commands_append(vrx_commands_t *list, const vrx_commands_t *source)
{
	return source && vrx_commands_append_range(list, source, 0, source->count, 0, source->data_size);
}

void vrx_commands_fini(vrx_commands_t *list)
{
	if (!list)
		return;
	free(list->commands);
	free(list->data);
	memset(list, 0, sizeof(*list));
}

static bool record(vrx_commands_t *list, vrx_recorded_command_t command)
{
	if (!list || !list->commands || !list->ring || !list->ring->mapped_base ||
	    list->generation != list->ring->generation || list->count >= list->capacity)
		return false;
	list->commands[list->count++] = command;
	return true;
}

bool vrx_commands_upload(vrx_commands_t *list, vrx_buffer_handle_t destination, uint32_t destination_offset, uint32_t source_offset, uint32_t size)
{
	if (!destination.generation || !size)
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_UPLOAD};
	cmd.value.upload.buffer = destination;
	cmd.value.upload.destination = destination_offset;
	cmd.value.upload.source = source_offset;
	cmd.value.upload.size = size;
	return record(list, cmd);
}

bool vrx_commands_begin_render(vrx_commands_t *list, const vrx_render_pass_desc_t *pass)
{
	if (!pass)
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_BEGIN_RENDER};
	cmd.value.pass = *pass;
	return record(list, cmd);
}

bool vrx_commands_end_render(vrx_commands_t *list)
{
	return record(list, (vrx_recorded_command_t){.op = VRX_CMD_END_RENDER});
}

bool vrx_commands_bind_pipeline(vrx_commands_t *list, uint32_t pipeline)
{
	vrx_recorded_command_t cmd = {.op = VRX_CMD_BIND_PIPELINE};
	cmd.value.pipeline = pipeline;
	return record(list, cmd);
}

bool vrx_commands_bind_vertex(vrx_commands_t *list, uint32_t slot, vrx_buffer_handle_t buffer, uint32_t offset)
{
	if (!buffer.generation)
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_BIND_VERTEX};
	cmd.value.vertex.buffer = buffer;
	cmd.value.vertex.slot = slot;
	cmd.value.vertex.offset = offset;
	return record(list, cmd);
}

bool vrx_commands_bind_index(vrx_commands_t *list, vrx_buffer_handle_t buffer, uint32_t offset, uint32_t index_size)
{
	if (!buffer.generation || (index_size != 2 && index_size != 4))
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_BIND_INDEX};
	cmd.value.index.buffer = buffer;
	cmd.value.index.offset = offset;
	cmd.value.index.size = index_size;
	return record(list, cmd);
}

bool vrx_commands_bind_storage(vrx_commands_t *list, vrx_shader_stage_t stage, uint32_t slot, vrx_buffer_handle_t buffer)
{
	if (!buffer.generation || (stage != VRX_STAGE_VERTEX && stage != VRX_STAGE_FRAGMENT))
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_BIND_STORAGE};
	cmd.value.storage.buffer = buffer;
	cmd.value.storage.stage = stage;
	cmd.value.storage.slot = slot;
	return record(list, cmd);
}

bool vrx_commands_bind_sampler(vrx_commands_t *list, vrx_shader_stage_t stage, uint32_t slot, vrx_texture_handle_t texture, uint32_t sampler)
{
	if (!texture.generation || (stage != VRX_STAGE_VERTEX && stage != VRX_STAGE_FRAGMENT))
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_BIND_SAMPLER};
	cmd.value.sampler.texture = texture;
	cmd.value.sampler.stage = stage;
	cmd.value.sampler.slot = slot;
	cmd.value.sampler.sampler = sampler;
	return record(list, cmd);
}

bool vrx_commands_uniform(vrx_commands_t *list, vrx_shader_stage_t stage, uint32_t slot, const void *data, uint32_t size)
{
	if (!list || !data || !size || (stage != VRX_STAGE_VERTEX && stage != VRX_STAGE_FRAGMENT) ||
	    list->data_size > list->data_capacity || size > list->data_capacity - list->data_size)
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_UNIFORM};
	cmd.value.uniform.stage = stage;
	cmd.value.uniform.slot = slot;
	cmd.value.uniform.offset = list->data_size;
	cmd.value.uniform.size = size;
	if (!record(list, cmd))
		return false;
	memcpy(list->data + list->data_size, data, size);
	list->data_size += size;
	return true;
}

bool vrx_commands_draw(vrx_commands_t *list, uint32_t count, uint32_t instances, uint32_t first_vertex, uint32_t first_instance)
{
	if (!count || !instances)
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_DRAW};
	cmd.value.draw.count = count;
	cmd.value.draw.instances = instances;
	cmd.value.draw.first = first_vertex;
	cmd.value.draw.first_instance = first_instance;
	return record(list, cmd);
}

bool vrx_commands_draw_indexed(vrx_commands_t *list, uint32_t count, uint32_t instances, uint32_t first_index, int32_t vertex_offset, uint32_t first_instance)
{
	if (!count || !instances)
		return false;
	vrx_recorded_command_t cmd = {.op = VRX_CMD_DRAW_INDEXED};
	cmd.value.draw.count = count;
	cmd.value.draw.instances = instances;
	cmd.value.draw.first = first_index;
	cmd.value.draw.vertex_offset = vertex_offset;
	cmd.value.draw.first_instance = first_instance;
	return record(list, cmd);
}
