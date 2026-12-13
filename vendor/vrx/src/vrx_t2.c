#include "vrx/vrx_t2.h"
#include "vrx_cmd_internal.h"
#include <stdlib.h>
#include <string.h>

struct vrx_t2_packet {
	uint32_t pass, pipeline;
	uint64_t key;
	size_t start, count, data_start, data_size;
	vrx_pipeline_requirements_t bindings;
};

struct vrx_t2_sort_entry {
	const vrx_t2_producer_t *producer;
	const vrx_t2_packet_t *packet;
	size_t producer_order, packet_order;
};

bool vrx_t2_producer_init(vrx_t2_producer_t *producer, size_t max_packets,
    size_t max_commands, size_t max_uniform_bytes)
{
	if (!producer)
		return false;
	memset(producer, 0, sizeof(*producer));
	if (!max_packets || max_packets > SIZE_MAX / sizeof(*producer->packets) ||
	    !vrx_commands_init(&producer->commands, max_commands, max_uniform_bytes))
		return false;
	producer->packets = calloc(max_packets, sizeof(*producer->packets));
	if (!producer->packets) {
		vrx_commands_fini(&producer->commands);
		return false;
	}
	producer->capacity = max_packets;
	return true;
}

bool vrx_t2_producer_reset(vrx_t2_producer_t *producer, const vrx_gring_allocator_t *ring)
{
	if (!producer || !producer->packets || !vrx_commands_reset(&producer->commands, ring))
		return false;
	producer->count = 0;
	return true;
}

void vrx_t2_producer_fini(vrx_t2_producer_t *producer)
{
	if (!producer)
		return;
	vrx_commands_fini(&producer->commands);
	free(producer->packets);
	memset(producer, 0, sizeof(*producer));
}

static bool mark(uint32_t *mask, uint32_t slot)
{
	if (slot >= 32 || (*mask & (1u << slot)))
		return false;
	*mask |= 1u << slot;
	return true;
}

static uint32_t *stage_mask(vrx_shader_stage_t stage, uint32_t *vertex, uint32_t *fragment)
{
	if (stage == VRX_STAGE_VERTEX)
		return vertex;
	if (stage == VRX_STAGE_FRAGMENT)
		return fragment;
	return NULL;
}

bool vrx_t2_producer_draw(vrx_t2_producer_t *producer, const vrx_t2_draw_t *draw)
{
	if (!producer || !producer->packets || producer->count >= producer->capacity || !draw ||
	    !draw->count || !draw->instances || draw->vertex_count > 32 || draw->storage_count > 64 ||
	    draw->sampler_count > 64 || draw->uniform_count > 64 ||
	    (draw->vertex_count && !draw->vertices) || (draw->storage_count && !draw->storage) ||
	    (draw->sampler_count && !draw->samplers) || (draw->uniform_count && !draw->uniforms) ||
	    (draw->indexed && (!draw->index_buffer.generation || (draw->index_size != 2 && draw->index_size != 4))))
		return false;
	vrx_pipeline_requirements_t present = {0};
	for (size_t i = 0; i < draw->vertex_count; ++i)
		if (!draw->vertices[i].buffer.generation || !mark(&present.vertex_buffers, draw->vertices[i].slot))
			return false;
	for (size_t i = 0; i < draw->storage_count; ++i) {
		const vrx_t2_storage_t *binding = &draw->storage[i];
		uint32_t *mask = stage_mask(binding->stage, &present.vertex_storage, &present.fragment_storage);
		if (!mask || !binding->buffer.generation || !mark(mask, binding->slot))
			return false;
	}
	for (size_t i = 0; i < draw->sampler_count; ++i) {
		const vrx_t2_sampler_t *binding = &draw->samplers[i];
		uint32_t *mask = stage_mask(binding->stage, &present.vertex_samplers, &present.fragment_samplers);
		if (!mask || !binding->texture.generation || !mark(mask, binding->slot))
			return false;
	}
	for (size_t i = 0; i < draw->uniform_count; ++i) {
		const vrx_t2_uniform_t *binding = &draw->uniforms[i];
		uint32_t *mask = stage_mask(binding->stage, &present.vertex_uniforms, &present.fragment_uniforms);
		if (!mask || !binding->data || !binding->size || !mark(mask, binding->slot))
			return false;
	}
	vrx_commands_t *commands = &producer->commands;
	size_t start = commands->count, data_start = commands->data_size;
	bool ok = vrx_commands_bind_pipeline(commands, draw->pipeline);
	for (size_t i = 0; ok && i < draw->vertex_count; ++i)
		ok = vrx_commands_bind_vertex(commands, draw->vertices[i].slot, draw->vertices[i].buffer, draw->vertices[i].offset);
	for (size_t i = 0; ok && i < draw->storage_count; ++i)
		ok = vrx_commands_bind_storage(commands, draw->storage[i].stage, draw->storage[i].slot, draw->storage[i].buffer);
	for (size_t i = 0; ok && i < draw->sampler_count; ++i)
		ok = vrx_commands_bind_sampler(commands, draw->samplers[i].stage, draw->samplers[i].slot,
		    draw->samplers[i].texture, draw->samplers[i].sampler);
	for (size_t i = 0; ok && i < draw->uniform_count; ++i)
		ok = vrx_commands_uniform(commands, draw->uniforms[i].stage, draw->uniforms[i].slot,
		    draw->uniforms[i].data, draw->uniforms[i].size);
	if (ok && draw->indexed)
		ok = vrx_commands_bind_index(commands, draw->index_buffer, draw->index_offset, draw->index_size);
	if (ok)
		ok = draw->indexed ?
		    vrx_commands_draw_indexed(commands, draw->count, draw->instances, draw->first, draw->vertex_offset, draw->first_instance) :
		    vrx_commands_draw(commands, draw->count, draw->instances, draw->first, draw->first_instance);
	if (!ok) {
		commands->count = start;
		commands->data_size = data_start;
		return false;
	}
	producer->packets[producer->count++] = (vrx_t2_packet_t){
		.pass = draw->pass, .pipeline = draw->pipeline, .key = draw->key,
		.start = start, .count = commands->count - start,
		.data_start = data_start, .data_size = commands->data_size - data_start,
		.bindings = present
	};
	return true;
}

bool vrx_t2_collector_init(vrx_t2_collector_t *collector, size_t max_packets)
{
	if (!collector)
		return false;
	memset(collector, 0, sizeof(*collector));
	if (!max_packets || max_packets > SIZE_MAX / sizeof(*collector->entries))
		return false;
	collector->entries = calloc(max_packets, sizeof(*collector->entries));
	if (!collector->entries)
		return false;
	collector->capacity = max_packets;
	return true;
}

void vrx_t2_collector_fini(vrx_t2_collector_t *collector)
{
	if (!collector)
		return;
	free(collector->entries);
	memset(collector, 0, sizeof(*collector));
}

static bool requirements_met(const vrx_pipeline_requirements_t *have, const vrx_pipeline_requirements_t *need)
{
	return (have->vertex_buffers & need->vertex_buffers) == need->vertex_buffers &&
	    (have->vertex_storage & need->vertex_storage) == need->vertex_storage &&
	    (have->fragment_storage & need->fragment_storage) == need->fragment_storage &&
	    (have->vertex_samplers & need->vertex_samplers) == need->vertex_samplers &&
	    (have->fragment_samplers & need->fragment_samplers) == need->fragment_samplers &&
	    (have->vertex_uniforms & need->vertex_uniforms) == need->vertex_uniforms &&
	    (have->fragment_uniforms & need->fragment_uniforms) == need->fragment_uniforms;
}

static bool before(const vrx_t2_sort_entry_t *a, const vrx_t2_sort_entry_t *b)
{
	if (a->packet->key != b->packet->key)
		return a->packet->key < b->packet->key;
	if (a->producer_order != b->producer_order)
		return a->producer_order < b->producer_order;
	return a->packet_order < b->packet_order;
}

static void sift_down(vrx_t2_sort_entry_t *entries, size_t root, size_t count)
{
	while (root < count / 2) {
		size_t child = root * 2 + 1;
		if (child + 1 < count && before(&entries[child], &entries[child + 1]))
			++child;
		if (!before(&entries[root], &entries[child]))
			break;
		vrx_t2_sort_entry_t tmp = entries[root];
		entries[root] = entries[child];
		entries[child] = tmp;
		root = child;
	}
}

static void sort_entries(vrx_t2_sort_entry_t *entries, size_t count)
{
	for (size_t i = count / 2; i > 0; --i)
		sift_down(entries, i - 1, count);
	for (size_t end = count; end > 1; --end) {
		vrx_t2_sort_entry_t tmp = entries[0];
		entries[0] = entries[end - 1];
		entries[end - 1] = tmp;
		sift_down(entries, 0, end - 1);
	}
}

static bool known_pass(uint32_t pass, const uint32_t *passes, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		if (passes[i] == pass)
			return true;
	return false;
}

bool vrx_t2_emit_pass(vrx_t2_collector_t *collector, vrx_commands_t *destination,
    uint32_t pass, const uint32_t *passes, size_t pass_count,
    vrx_t2_producer_t *const *producers, size_t producer_count,
    const vrx_pipeline_requirements_t *requirements, size_t pipeline_count)
{
	if (!collector || !collector->entries || !destination || !destination->commands ||
	    !destination->ring || !destination->ring->mapped_base ||
	    destination->generation != destination->ring->generation ||
	    destination->count > destination->capacity || destination->data_size > destination->data_capacity ||
	    !passes || !pass_count || !known_pass(pass, passes, pass_count) ||
	    (producer_count && !producers) || (pipeline_count && !requirements))
		return false;
	for (size_t i = 0; i < pass_count; ++i)
		for (size_t j = 0; j < i; ++j)
			if (passes[i] == passes[j])
				return false;
	size_t count = 0, commands_needed = 0, data_needed = 0;
	for (size_t i = 0; i < producer_count; ++i) {
		const vrx_t2_producer_t *producer = producers[i];
		if (!producer || !producer->packets || producer->count > producer->capacity ||
		    producer->commands.ring != destination->ring ||
		    producer->commands.generation != destination->generation)
			return false;
		for (size_t j = 0; j < i; ++j)
			if (producers[j] == producer)
				return false;
		for (size_t j = 0; j < producer->count; ++j) {
			const vrx_t2_packet_t *packet = &producer->packets[j];
			if (!known_pass(packet->pass, passes, pass_count) || packet->pipeline >= pipeline_count ||
			    !requirements_met(&packet->bindings, &requirements[packet->pipeline]))
				return false;
			if (packet->pass != pass)
				continue;
			if (count >= collector->capacity ||
			    packet->count > destination->capacity - destination->count - commands_needed ||
			    packet->data_size > destination->data_capacity - destination->data_size - data_needed)
				return false;
			commands_needed += packet->count;
			data_needed += packet->data_size;
			collector->entries[count++] = (vrx_t2_sort_entry_t){producer, packet, i, j};
		}
	}
	sort_entries(collector->entries, count);
	size_t original_count = destination->count, original_data_size = destination->data_size;
	for (size_t i = 0; i < count; ++i) {
		const vrx_t2_sort_entry_t *entry = &collector->entries[i];
		const vrx_t2_packet_t *packet = entry->packet;
		if (!vrx_commands_append_range(destination, &entry->producer->commands,
		    packet->start, packet->count, packet->data_start, packet->data_size)) {
			destination->count = original_count;
			destination->data_size = original_data_size;
			return false;
		}
	}
	return true;
}
