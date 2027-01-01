/* Milestone 22. Measure vrx_batch_phase on already ordered native entries.
 * Use the same packet builder and exact expectations for both revisions. */
#include "packet_phase.h"
#include <string.h>
#include <time.h>

static uint64_t now(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

enum { N = 4096 };

static void measure(const char *label, unsigned width, bool words, bool selected)
{
	static Packet      data[N];
	static vrx_entry_t original[N], entries[N], scratch[N];
	unsigned           limit = words ? 2 : 127;
	unsigned           bytes = N * width * sizeof(vrx_instance_record_t);
	for (unsigned i = 0; i < N; ++i) {
		unsigned material = words ? 0 : i / 128;
		data[i]           = indexed(i, material, width);
		original[i]       = (vrx_entry_t){.packet = &data[i].header, .key = ((uint64_t)material << 32) | i};
		if (words) {
			data[i].draw.geometry.vertices.byte_offset = 60 * ("ABCA"[i % 4] - 'A');
			if (!(i % 4))
				scratch[i].interval = (vrx_interval_t){i + 4, false};
		}
	}
	if (!words)
		scratch[0].interval = (vrx_interval_t){N, width == 1};
	vrx_phase_plan_t phase = {.entries = entries, .scratch = scratch, .count = N, .order = VRX_PHASE_UNORDERED};
#ifdef CONTROL_E7AC1BD
	const vrx_upload_plan_t uploads  = {.limits.storage_bytes = bytes};
	const vrx_snapshot_t    snapshot = {.uploads = &uploads, .device.max_instances = limit};
	const vrx_inputs_t      inputs   = {.snapshot = &snapshot, .mode = VRX_COMPILE_OPTIMIZED};
	const vrx_inputs_t     *limits   = &inputs;
#else
	vrx_batch_limits_t limits = {limit, bytes, true};
#endif
	unsigned repeats = words ? 128 : 1024;
	uint64_t total   = 0;
	for (int run = -16; run < (int)repeats; ++run) {
		memcpy(entries, original, sizeof(entries));
		allocations      = 0;
		uint64_t start   = now();
		bool     ok      = vrx_batch_phase(&phase, limits);
		uint64_t elapsed = now() - start;
		assert(ok && (run == -16 || !allocations));
		assert(phase.table_bytes == bytes && phase.used == phase.tables && !phase.generated);
		if (run >= 0)
			total += elapsed;
		/* Check the full order, splits and interval ends outside the clock. */
		for (unsigned i = 0; i < N; ++i) {
			unsigned id = selected ? i / 4 * 4 + ("0312"[i % 4] - '0') : i;
			assert(entries[i].packet == original[id].packet && entries[i].key == original[id].key);
		}
		unsigned pos = 0;
		for (size_t j = 0; j < phase.used; ++j) {
			vrx_batch_t b = phase.batches[j];
			unsigned    n = words ? (selected && pos % 4 == 0 ? 2 : 1) : 128 * width - pos % (128 * width);
			if (n > limit)
				n = limit;
			assert(b.first == pos / width && b.skip == pos % width && b.instances == n && !b.request);
			pos += n;
			assert(b.end == (pos + width - 1) / width);
		}
		assert(pos == N * width);
	}
	printf("%s,%zu,%u,%llu\n", label, phase.used, repeats, (unsigned long long)total);
	free(phase.batches);
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	if (!strcmp(argv[1], "production")) {
		measure("state", 1, false, false);
		measure("split", 17, false, false);
	}
	measure(argv[1], 1, true, !strcmp(argv[1], "select"));
}
