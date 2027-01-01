/* Phase-local checks. Supply the facts established by validation and
 * ordering. No instance tables, device resources or reference records. */
#include "../support/packet_phase.h"

/* Equal length classes have known endpoints at multiples of the device
 * limit relative to their origin, with a final possibly short draw. */
static void spans(unsigned classes, unsigned packets, unsigned instances, unsigned limit)
{
	static Packet      data[4096];
	static vrx_entry_t entries[4096];
	unsigned           n = classes * packets, length = packets * instances;
	assert(n <= 4096);
	for (unsigned i = 0; i < n; ++i) {
		data[i]    = indexed(i, i / packets, instances);
		entries[i] = (vrx_entry_t){.packet = &data[i].header, .key = ((uint64_t)(i / packets) << 32) | i};
	}
	vrx_entry_t        scratch = {.interval = {n, instances == 1}};
	vrx_phase_plan_t   phase   = {.entries = entries, .scratch = &scratch, .count = n};
	vrx_batch_limits_t limits  = {limit, n * instances * sizeof(vrx_instance_record_t), true};
	allocations                = 0;
	assert(vrx_batch_phase(&phase, limits));
	unsigned draws = (length + limit - 1) / limit;
	assert(phase.used == classes * draws && phase.tables == phase.used);
	assert(phase.table_bytes == limits.storage_bytes && !phase.generated);
	unsigned slices = 0, combined = 0;
	for (unsigned i = 0; i < phase.used; ++i) {
		vrx_batch_t b     = phase.batches[i];
		unsigned    first = i / draws * packets, start = i % draws * limit;
		unsigned    end = i % draws == draws - 1 ? length : start + limit;
		assert(b.first == first + start / instances && b.skip == start % instances);
		assert(b.end == first + (end + instances - 1) / instances);
		assert(b.instances == end - start && !b.request);
		slices += b.end - b.first;
		combined += b.end - b.first > 1;
	}
	assert(phase.combined == combined);
	printf("packets=%u instances/packet=%u limit=%u draws=%zu slices=%u allocations=%u retained=%zu B\n",
	n, instances, limit, phase.used, slices, allocations, phase.capacity * sizeof(*phase.batches));

	/* The last record still has to fit in the table budget. Reuse
	 * the existing output on both the failed and successful retry. */
	allocations = 0;
	--limits.storage_bytes;
	assert(!vrx_batch_phase(&phase, limits));
	++limits.storage_bytes;
	assert(vrx_batch_phase(&phase, limits) && !allocations);
	free(phase.batches);
}

/* Two four-record inputs at capacity three. The second batch can
 * cross the packet boundary only when the interval and mode allow it.
 * Check every field after a one-byte failure and again on retry. */
static void trace(bool boundary, bool combine)
{
	Packet data[]                = {indexed(2, 0, 4), indexed(1, 0, 4)};
	data[0].header.flags         = boundary ? VRX_BOUNDARY_BEFORE : 0;
	vrx_entry_t        entries[] = {{.packet = &data[0].header, .key = 2}, {.packet = &data[1].header, .key = 1}};
	vrx_entry_t        scratch[2];
	vrx_order_inputs_t inputs   = {.optimized = combine, .has_boundaries = boundary};
	vrx_phase_plan_t   phase    = {.entries = entries, .scratch = scratch, .count = 2};
	vrx_batch_limits_t limits   = {3, 8 * sizeof(vrx_instance_record_t), combine};
	const vrx_batch_t  joined[] = {{0, 1, 0, 3, 0}, {0, 2, 3, 3, 0}, {1, 2, 2, 2, 0}};
	const vrx_batch_t  split[]  = {{0, 1, 0, 3, 0}, {0, 1, 3, 1, 0}, {1, 2, 0, 3, 0}, {1, 2, 3, 1, 0}};
	bool               isolated = boundary || !combine;
	const vrx_batch_t *expected = isolated ? split : joined;
	unsigned           n        = isolated ? 4 : 3;
	allocations                 = 0;
	for (unsigned retry = 0; retry < 2; ++retry) {
		limits.storage_bytes = 8 * sizeof(vrx_instance_record_t) - !retry;
		assert(vrx_order_phase(&phase, &inputs));
		assert(phase.entries[0].packet == &data[1].header && phase.entries[1].packet == &data[0].header);
		assert(phase.scratch[0].interval.end == (boundary ? 1u : 2u));
		assert(vrx_batch_phase(&phase, limits) == (bool)retry);
		assert(phase.used == n - !retry && phase.tables == phase.used && allocations == 1);
		assert(phase.combined == !isolated && !phase.generated);
		unsigned records = 0;
		for (size_t i = 0; i < phase.used; ++i) {
			vrx_batch_t b = phase.batches[i], e = expected[i];
			assert(b.first == e.first && b.end == e.end && b.skip == e.skip);
			assert(b.instances == e.instances && !b.request);
			records += b.instances;
		}
		assert(phase.table_bytes == records * sizeof(vrx_instance_record_t));
	}
	printf("fixed packets=12 boundary=%d combine=%d ends=", boundary, combine);
	unsigned end = 0;
	for (size_t i = 0; i < phase.used; ++i)
		printf("%u", end += phase.batches[i].instances);
	puts(" byte rejection and retry passed");
	free(phase.batches);
}

static void mixed(void)
{
	/* Two frame owners can join. A change of ID mode or resident
	 * binding breaks the run. Even two identical fixed draws stay apart. */
	Packet      data[12];
	vrx_entry_t entries[12], scratch[12] = {0};
	for (unsigned i = 0; i < 12; ++i) {
		data[i]    = indexed(i, 0, 1);
		entries[i] = (vrx_entry_t){.packet = &data[i].header, .key = i};
	}
	data[1].draw.instance_owner = 2;
	data[2].draw.flags |= VRX_GCMD_INDEXED_LOGICAL_IDS;
	data[3].draw.instance_owner = data[4].draw.instance_owner = VRX_RESIDENT_OWNER;
	data[5].draw.instance_owner                               = VRX_RESIDENT_OWNER + 1;
	data[6].draw.flags = data[7].draw.flags = 0;
	struct {
		vrx_packet_t     header;
		vrx_gcmd_array_t draw;
	} array           = {.header = {.tag = VRX_ARRAY, .sequence = 8}, .draw.instance_count = 2};
	entries[8].packet = &array.header;
	struct {
		Packet               packet;
		vrx_argument_input_t args;
	} generated                   = {.packet = indexed(9, 0, 2)};
	generated.packet.header.flags = VRX_PACKET_GENERATED | VRX_PACKET_INDIRECT;
	generated.packet.draw.flags   = 0;
	entries[9].packet             = &generated.packet.header;
	scratch[0].interval           = (vrx_interval_t){12, false};
	vrx_phase_plan_t   phase      = {.entries = entries, .scratch = scratch, .count = 12};
	vrx_batch_limits_t limits     = {4, 10 * sizeof(vrx_instance_record_t), true};
	assert(vrx_batch_phase(&phase, limits));
	const unsigned ends[] = {2, 3, 5, 6, 7, 8, 9, 10, 12};
	assert(phase.used == sizeof(ends) / sizeof(*ends));
	assert(phase.combined == 3 && phase.generated == 1 && phase.tables == 7);
	assert(phase.table_bytes == limits.storage_bytes);
	for (unsigned i = 0; i < phase.used; ++i) {
		vrx_batch_t b        = phase.batches[i];
		bool        external = b.first == 8 || b.first == 9;
		assert(b.first == (i ? ends[i - 1] : 0) && b.end == ends[i] && !b.skip);
		assert(b.instances == (external ? 2 : b.end - b.first));
		assert(b.request == (external ? UINT32_MAX : 0));
	}
	free(phase.batches);
	puts("Mixed ID modes, payload bindings, isolated draws and table ownership passed");
}

int main(void)
{
	spans(1, 3, 1, 2);
	spans(32, 128, 1, 127);
	spans(32, 128, 17, 127);
	spans(1, 1, 1u << 27, (1u << 26) - 1);
	trace(false, true);
	trace(true, true);
	trace(false, false);
	mixed();
	return 0;
}
