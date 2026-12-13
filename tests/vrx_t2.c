#include <vrx.h>
#include "../vendor/vrx/src/vrx_cmd_internal.h"
#include <assert.h>
#include <pthread.h>
#include <stdalign.h>
#include <string.h>

typedef struct {
	vrx_t2_producer_t *producer;
	unsigned id;
} worker_t;

static bool record_draw(vrx_t2_producer_t *producer, uint32_t pass, uint64_t key, uint32_t id,
    uint32_t pipeline, bool complete)
{
	vrx_t2_vertex_t vertex = {0, {3, 10}, 4};
	vrx_t2_storage_t storage[] = {
		{VRX_STAGE_VERTEX, 2, {4, 11}}, {VRX_STAGE_FRAGMENT, 3, {5, 12}}
	};
	vrx_t2_sampler_t samplers[] = {
		{VRX_STAGE_VERTEX, 1, {6, 13}, 0}, {VRX_STAGE_FRAGMENT, 4, {7, 14}, 1}
	};
	uint32_t values[] = {id, id + 100};
	vrx_t2_uniform_t uniforms[] = {
		{VRX_STAGE_VERTEX, 0, &values[0], sizeof(values[0])},
		{VRX_STAGE_FRAGMENT, 1, &values[1], sizeof(values[1])}
	};
	vrx_t2_draw_t draw = {
		.pass = pass, .key = key, .pipeline = pipeline,
		.vertices = &vertex, .vertex_count = 1,
		.storage = storage, .storage_count = complete ? 2 : 0,
		.samplers = samplers, .sampler_count = 2,
		.uniforms = uniforms, .uniform_count = 2,
		.indexed = (id & 1u) != 0, .index_buffer = {8, 15}, .index_size = 2,
		.count = id, .instances = 1
	};
	bool result = vrx_t2_producer_draw(producer, &draw);
	memset(values, 0, sizeof(values));
	return result;
}

static void *produce(void *arg)
{
	worker_t *worker = arg;
	if (worker->id == 0) {
		assert(record_draw(worker->producer, 20, 5, 11, 0, true));
		assert(record_draw(worker->producer, 10, 9, 12, 1, true));
		assert(record_draw(worker->producer, 10, 2, 13, 0, true));
		assert(record_draw(worker->producer, 20, 5, 14, 1, true));
	} else {
		assert(record_draw(worker->producer, 10, 2, 21, 1, true));
		assert(record_draw(worker->producer, 20, 1, 22, 0, true));
		assert(record_draw(worker->producer, 20, 5, 23, 1, true));
	}
	return NULL;
}

static void check_draws(const vrx_commands_t *commands, const uint32_t *expected, size_t count)
{
	size_t draws = 0;
	uint32_t vertex_uniform = 0, fragment_uniform = 0;
	unsigned pipelines = 0, vertices = 0, storage = 0, samplers = 0, index = 0;
	for (size_t i = 0; i < commands->count; ++i) {
		const vrx_recorded_command_t *command = &commands->commands[i];
		switch (command->op) {
		case VRX_CMD_BIND_PIPELINE: ++pipelines; break;
		case VRX_CMD_BIND_VERTEX: ++vertices; break;
		case VRX_CMD_BIND_STORAGE: ++storage; break;
		case VRX_CMD_BIND_SAMPLER: ++samplers; break;
		case VRX_CMD_BIND_INDEX: ++index; break;
		case VRX_CMD_UNIFORM: {
			uint32_t value;
			memcpy(&value, commands->data + command->value.uniform.offset, sizeof(value));
			if (command->value.uniform.stage == VRX_STAGE_VERTEX)
				vertex_uniform = value;
			else
				fragment_uniform = value;
			break;
		}
		case VRX_CMD_DRAW:
		case VRX_CMD_DRAW_INDEXED:
			assert(draws < count && command->value.draw.count == expected[draws]);
			assert(vertex_uniform == expected[draws] && fragment_uniform == expected[draws] + 100);
			++draws;
			break;
		default: assert(false);
		}
	}
	assert(draws == count && pipelines == count && vertices == count &&
	    storage == 2 * count && samplers == 2 * count && index == 2);
}

int main(void)
{
	static alignas(256) unsigned char staging[256];
	vrx_gring_allocator_t ring;
	assert(vrx_gring_allocator_init(&ring, sizeof(staging)));
	assert(vrx_gring_begin(&ring, 0, staging));
	vrx_t2_producer_t producers[2];
	vrx_t2_producer_t *producer_order[] = {&producers[0], &producers[1]};
	for (size_t i = 0; i < 2; ++i) {
		assert(vrx_t2_producer_init(&producers[i], 8, 80, 128));
		assert(vrx_t2_producer_reset(&producers[i], &ring));
	}
	pthread_t threads[2];
	worker_t workers[] = {{&producers[0], 0}, {&producers[1], 1}};
	for (size_t i = 0; i < 2; ++i)
		assert(!pthread_create(&threads[i], NULL, produce, &workers[i]));
	for (size_t i = 0; i < 2; ++i)
		assert(!pthread_join(threads[i], NULL));
	const vrx_pipeline_requirements_t requirements[] = {
		{.vertex_buffers = 1, .vertex_storage = 1u << 2, .fragment_storage = 1u << 3,
		 .vertex_samplers = 1u << 1, .fragment_samplers = 1u << 4,
		 .vertex_uniforms = 1, .fragment_uniforms = 1u << 1},
		{.vertex_buffers = 1, .vertex_uniforms = 1}
	};
	const uint32_t passes[] = {10, 20};
	vrx_t2_collector_t collector;
	assert(vrx_t2_collector_init(&collector, 4));
	vrx_t2_producer_t limited;
	assert(vrx_t2_producer_init(&limited, 1, 2, 4));
	assert(vrx_t2_producer_reset(&limited, &ring));
	uint32_t dirty_offset, dirty_size, after_offset, after_size;
	vrx_gring_get_dirty_range(&ring, &dirty_offset, &dirty_size);
	assert(!record_draw(&limited, 10, 1, 7, 0, true));
	vrx_gring_get_dirty_range(&ring, &after_offset, &after_size);
	assert(limited.count == 0 && limited.commands.count == 0 && limited.commands.data_size == 0 &&
	    dirty_offset == after_offset && dirty_size == after_size);
	vrx_t2_producer_fini(&limited);
	vrx_commands_t output;
	assert(vrx_commands_init(&output, 50, 64));
	assert(vrx_commands_reset(&output, &ring));
	assert(vrx_t2_emit_pass(&collector, &output, 10, passes, 2, producer_order, 2, requirements, 2));
	const uint32_t first_order[] = {13, 21, 12};
	check_draws(&output, first_order, 3);
	assert(vrx_commands_reset(&output, &ring));
	assert(vrx_t2_emit_pass(&collector, &output, 20, passes, 2, producer_order, 2, requirements, 2));
	const uint32_t second_order[] = {22, 11, 14, 23};
	check_draws(&output, second_order, 4);
	vrx_commands_t exact;
	assert(vrx_commands_init(&exact, output.count, output.data_size));
	assert(vrx_commands_reset(&exact, &ring));
	assert(vrx_t2_emit_pass(&collector, &exact, 20, passes, 2, producer_order, 2, requirements, 2));
	assert(exact.count == exact.capacity && exact.data_size == exact.data_capacity);
	check_draws(&exact, second_order, 4);
	size_t exact_count = exact.count, exact_data = exact.data_size;
	assert(!vrx_t2_emit_pass(&collector, &exact, 20, passes, 2, producer_order, 2, requirements, 2));
	assert(exact.count == exact_count && exact.data_size == exact_data);
	vrx_commands_fini(&exact);
	vrx_t2_collector_t undersized;
	assert(vrx_t2_collector_init(&undersized, 3));
	assert(vrx_commands_reset(&output, &ring));
	assert(!vrx_t2_emit_pass(&undersized, &output, 20, passes, 2, producer_order, 2, requirements, 2));
	assert(output.count == 0 && output.data_size == 0);
	vrx_t2_collector_fini(&undersized);

	size_t original_count = output.count, original_data = output.data_size;
	const uint32_t duplicate_passes[] = {10, 10};
	assert(!vrx_t2_emit_pass(&collector, &output, 10, duplicate_passes, 2, producer_order, 2, requirements, 2));
	assert(output.count == original_count && output.data_size == original_data);
	vrx_t2_producer_t *duplicates[] = {&producers[0], &producers[0]};
	assert(!vrx_t2_emit_pass(&collector, &output, 10, passes, 2, duplicates, 2, requirements, 2));
	assert(output.count == original_count && output.data_size == original_data);
	assert(record_draw(&producers[1], 10, 8, 31, 0, false));
	assert(!vrx_t2_emit_pass(&collector, &output, 10, passes, 2, producer_order, 2, requirements, 2));
	assert(output.count == original_count && output.data_size == original_data);
	assert(vrx_t2_producer_reset(&producers[1], &ring));
	assert(record_draw(&producers[1], 99, 0, 31, 1, true));
	assert(!vrx_t2_emit_pass(&collector, &output, 10, passes, 2, producer_order, 2, requirements, 2));
	assert(output.count == original_count && output.data_size == original_data);
	assert(vrx_t2_producer_reset(&producers[1], &ring));

	vrx_commands_t small;
	assert(vrx_commands_init(&small, 2, 0) && vrx_commands_reset(&small, &ring));
	assert(vrx_commands_bind_pipeline(&small, 42));
	assert(!vrx_t2_emit_pass(&collector, &small, 10, passes, 2, producer_order, 2, requirements, 2));
	assert(small.count == 1 && small.data_size == 0 && small.commands[0].value.pipeline == 42);
	assert(vrx_gring_begin(&ring, 1, staging));
	assert(vrx_commands_reset(&small, &ring));
	assert(!vrx_t2_emit_pass(&collector, &small, 10, passes, 2, producer_order, 2, requirements, 2));
	assert(small.count == 0);
	vrx_commands_fini(&small);
	vrx_commands_fini(&output);
	vrx_t2_collector_fini(&collector);
	for (size_t i = 0; i < 2; ++i)
		vrx_t2_producer_fini(&producers[i]);
	return 0;
}
