/* Only the reference program, the input packets and the fixed device ABI
 * determine costs. After ref_check, distinct step names identify the
 * feasible order that determines the required state transitions. */
#include "observations.h"

const RefOrder *matching_order(const RefAnswers *answers, const RefTrace *trace)
{
	for (int i = 0; i < answers->logical; ++i) {
		const RefOrder *order = &answers->order[i];
		int             j     = 0;
		while (j < trace->nsteps && order->trace.run[j].step.name == trace->run[j].step.name)
			++j;
		if (j == trace->nsteps && order->trace.nsteps == j && order->partitions)
			return order;
	}
	CHECK(false);
	return NULL;
}

static size_t encoded_bytes(const Counts *c)
{
	size_t   begin   = c->groups ? sizeof(vrx_t2cmd_graph_pass_t) : sizeof(vrx_t2cmd_render_pass_t);
	unsigned markers = c->groups ? c->groups - c->passes : 0;
	return (2 * c->copy_passes + c->passes) * sizeof(vrx_t2cmd_op_t) +
	       c->uploads * sizeof(vrx_t2cmd_upload_buffer_t) +
	       c->copies * sizeof(vrx_t2cmd_copy_buffer_t) +
	       c->passes * begin + markers * sizeof(vrx_t2cmd_graph_group_t) +
	       (c->pipeline_binds + c->material_binds) * sizeof(vrx_t2cmd_bind_handle_t) +
	       (c->vertex_binds + c->index_binds) * sizeof(vrx_t2cmd_bind_buffer_t) +
	       (c->payload_binds + c->table_binds) * sizeof(vrx_t2cmd_bind_storage_t) +
	       c->pushes * sizeof(vrx_t2cmd_instance_index_offset_t) +
	       c->draws * sizeof(vrx_t2cmd_draw_t);
}

Counts bounds(const RefOrder *order, int minimum, const Profile *profile)
{
	const RefStep *previous             = NULL;
	unsigned       records[REF_OPS + 1] = {0};
	Counts         c                    = {0};
	for (int i = 0; i < order->trace.nsteps; ++i) {
		const RefStep *s = &order->trace.run[i].step;
		if (s->function == REF_ADD) {
			/* No two scheduled regions are adjacent at both ends. */
			++c.copies;
			c.copy_bytes += profile->copy_size;
			previous = NULL;
			continue;
		}
		unsigned packet = profile->packet[s->name];
		CHECK(packet && packet <= REF_OPS);
		records[packet] += s->nrecords;
		c.instances += s->nrecords;
		/* The low bit denotes a stored color continuation. Only the
		 * boundary pair can load here, with neither group observable. */
		unsigned group = s->parameter[3] / 2;
		bool     first = !previous || group != previous->parameter[3] / 2;
		bool     begin = !previous || (first && !(s->parameter[3] & 1));
		c.groups += first && group;
		c.passes += begin;
		bool reset = begin || s->parameter[0] != previous->parameter[0];
		c.pipeline_binds += reset;
		c.material_binds += reset || s->parameter[1] != previous->parameter[1];
		c.vertex_binds += reset || s->record[0].read[0].region != previous->record[0].read[0].region;
		previous = s;
	}
	c.stores      = c.passes;
	c.index_binds = c.payload_binds = c.table_binds = c.pipeline_binds;
	if (profile->mode == VRX_COMPILE_REFERENCE) {
		for (unsigned i = 1; i <= REF_OPS; ++i)
			c.draws += (records[i] + DRAW_CAPACITY - 1) / DRAW_CAPACITY;
	} else {
		c.draws = minimum - c.copies;
		/* Only the separated A draws qualify. A A B must use two calls. */
		if (profile->unordered_aba && order->minimum == minimum + 1)
			++c.draws;
	}
	c.pushes = c.draws;
	if (c.instances) {
		c.entry_bytes = PAYLOAD_BYTES;
		c.table_bytes = c.instances * sizeof(vrx_instance_record_t);
		/* Both ends are dense and aligned in the single storage arena. */
		c.uploads = profile->mode == VRX_COMPILE_REFERENCE ? RESERVATIONS + c.draws : 1;
	}
	c.copy_passes   = (c.uploads != 0) + c.copies;
	c.command_bytes = encoded_bytes(&c);
	return c;
}

/* A compiler batch spans at least one packet boundary inside a draw.
 * A capacity split inside a single packet contributes no such boundary. */
static unsigned combined(const Profile *profile, const Expansion *actual)
{
	unsigned at = 0, prior = 0, joined = 0;
	for (int i = 0; i < actual->trace.nsteps; ++i) {
		const RefStep *s      = &actual->trace.run[i].step;
		unsigned       packet = profile->packet[s->name];
		if (prior && packet && prior != packet && !(actual->cuts & (1u << (at - 1)))) {
			unsigned before = __builtin_popcount(actual->cuts & ((1u << at) - 1));
			joined |= 1u << before;
		}
		prior = packet;
		at += s->nrecords;
	}
	return __builtin_popcount(joined);
}

Difference check_counts(const Profile *profile, const Counts *limit, const Expansion *actual)
{
	const Counts *c = &actual->counts;
#define LIMIT(field)             \
	if (c->field > limit->field) \
		return (Difference) { #field, limit->field, c->field }
#define EXACT(field)              \
	if (c->field != limit->field) \
		return (Difference) { #field, limit->field, c->field }
	if (profile->mode == VRX_COMPILE_REFERENCE) {
		unsigned joined = combined(profile, actual);
		if (joined)
			return (Difference){"combined packets", 0, joined};
		EXACT(draws);
		EXACT(uploads);
	}
	LIMIT(draws);
	EXACT(instances);
	LIMIT(pushes);
	LIMIT(pipeline_binds);
	LIMIT(material_binds);
	LIMIT(vertex_binds);
	LIMIT(index_binds);
	LIMIT(payload_binds);
	LIMIT(table_binds);
	LIMIT(passes);
	LIMIT(loads);
	LIMIT(stores);
	EXACT(groups);
	LIMIT(copy_passes);
	LIMIT(uploads);
	EXACT(entry_bytes);
	EXACT(table_bytes);
	EXACT(copies);
	EXACT(copy_bytes);
	LIMIT(command_bytes);
#undef EXACT
#undef LIMIT
	return (Difference){0};
}

Difference check_counters(const Profile *profile, const Expansion *actual, const vrx_compile_stats_t *stats)
{
	const Counts *c       = &actual->counts;
	unsigned      packets = 0;
	for (int i = 1; i <= REF_OPS; ++i)
		if (profile->packet[i])
			packets |= 1u << profile->packet[i];
	unsigned reservations = packets ? RESERVATIONS : 0;
	unsigned staging      = c->entry_bytes + c->table_bytes;
#define COUNTER(field, value)                                       \
	do {                                                            \
		uint64_t expected = (value);                                \
		if (stats->field != expected)                               \
			return (Difference) { #field, expected, stats->field }; \
	} while (0)
	COUNTER(input_draws, __builtin_popcount(packets));
	COUNTER(emitted_draws, c->draws);
	COUNTER(batches, combined(profile, actual));
	COUNTER(instances, c->instances);
	COUNTER(pipeline_changes, c->pipeline_binds);
	COUNTER(material_changes, c->material_binds);
	COUNTER(buffer_changes, c->vertex_binds + c->index_binds + c->payload_binds + c->table_binds);
	COUNTER(sampler_changes, 0);
	COUNTER(declared_groups, profile->declared_groups);
	COUNTER(live_groups, c->groups + c->copies);
	COUNTER(render_groups, c->groups);
	COUNTER(render_passes, c->passes);
	COUNTER(attachment_loads, c->loads);
	COUNTER(attachment_stores, c->stores);
	COUNTER(dispatches, 0);
	COUNTER(uploads.reservations, reservations);
	COUNTER(uploads.useful_bytes, c->entry_bytes);
	COUNTER(uploads.entry_bytes, c->entry_bytes);
	COUNTER(uploads.tables, c->draws);
	COUNTER(uploads.table_bytes, c->table_bytes);
	COUNTER(uploads.occupied_bytes, staging);
	COUNTER(requested_copies, reservations + c->draws + c->copies);
	COUNTER(emitted_copies, c->uploads + c->copies);
	COUNTER(useful_bytes, staging + c->copy_bytes);
	COUNTER(transferred_bytes, staging + c->copy_bytes);
#undef COUNTER
	return (Difference){0};
}
