/* Native phase controls outside the capacity-two command matrix. */
#include "../../src/compiler/plan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned allocations;

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *ptr, size_t bytes)
{
	++allocations;
	return __real_realloc(ptr, bytes);
}

/* A B A or A B A A B A, recorded backwards. Sequence numbers and
 * exclusive batch ends are single digits. All packets have one instance. */
static void check(unsigned limit, unsigned boundary, const char *order, const char *ends)
{
	struct {
		vrx_packet_t         header;
		vrx_indexed_packet_t draw;
	} packets[6] = {0};
	vrx_entry_t entries[6], scratch[6];
	unsigned    n = strlen(order);
	for (unsigned i = 0; i < n; ++i) {
		unsigned id       = i + 1;
		unsigned mesh     = i % 3 == 1;
		packets[i].header = (vrx_packet_t){.tag = VRX_INDEXED, .sequence = id, .flags = id == boundary ? VRX_BOUNDARY_BEFORE : 0};
		packets[i].draw   = (vrx_indexed_packet_t){
		  .geometry       = {.vertices = {{1}, mesh * 60, 60}, .indices = {{2}, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3},
		  .instance_count = 1,
		  .instance_bytes = 4,
		  .instance_owner = id,
		  .flags          = VRX_GCMD_INDEXED_BATCHABLE};
		entries[n - id] = (vrx_entry_t){.packet = &packets[i].header, .key = id};
	}
	vrx_phase_plan_t     phase    = {.entries = entries, .scratch = scratch, .count = n, .order = VRX_PHASE_UNORDERED};
	vrx_upload_plan_t    uploads  = {.limits.storage_bytes = n * sizeof(vrx_instance_record_t)};
	const vrx_snapshot_t snapshot = {.uploads = &uploads, .device.max_instances = limit};
	const vrx_inputs_t   inputs   = {.snapshot = &snapshot, .mode = VRX_COMPILE_OPTIMIZED, .has_boundaries = boundary != 0};
	assert(vrx_order_phase(&phase, &inputs));
	for (unsigned i = 0; i < n; ++i)
		assert(phase.entries[i].packet == &packets[i].header);
	allocations = 0;
	assert(vrx_batch_phase(&phase, &inputs));
	assert(phase.used == strlen(ends) && phase.tables == phase.used);
	assert(phase.table_bytes == uploads.limits.storage_bytes && allocations == 1);
	for (unsigned i = 0; i < n; ++i) {
		unsigned id = order[i] - '0';
		assert(phase.entries[i].packet == &packets[id - 1].header && phase.entries[i].key == id);
	}
	for (unsigned i = 0, first = 0; i < phase.used; ++i) {
		vrx_batch_t batch = phase.batches[i];
		assert(batch.first == first && !batch.skip && batch.end == (unsigned)(ends[i] - '0'));
		assert(batch.instances == batch.end - first);
		first = batch.end;
	}
	printf("limit=%u boundary=%u order=%s ends=%s allocations=%u retained=%zu B\n",
	limit, boundary, order, ends, allocations, phase.capacity * sizeof(*phase.batches));

	/* A scoring error must fail the phase, even on a previously
	 * successful input. Retry from production order with no growth. */
	allocations = 0;
	assert(vrx_order_phase(&phase, &inputs));
	--uploads.limits.storage_bytes;
	assert(!vrx_batch_phase(&phase, &inputs));
	++uploads.limits.storage_bytes;
	assert(vrx_order_phase(&phase, &inputs));
	assert(vrx_batch_phase(&phase, &inputs) && !allocations);
	assert(phase.used == strlen(ends) && phase.table_bytes == uploads.limits.storage_bytes);
	free(phase.batches);
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	bool exchange = !strcmp(argv[1], "exchange");
	assert(exchange || !strcmp(argv[1], "production"));
	puts(argv[1]);
	check(1, 0, "123", "123");
	check(2, 0, exchange ? "213" : "123", exchange ? "13" : "123");
	check(2, 2, "123", "123"); /* A | B A cannot become B | A A. */
	check(2, 4, exchange ? "213546" : "123456", exchange ? "1346" : "123456");
	/* One interval gets only one exchange. A second could save another draw. */
	check(4, 0, exchange ? "213456" : "123456", exchange ? "1456" : "12456");
	return 0;
}
