/* Compare the two real planners on fixed, independently checked inputs.
 * No recording, T2, replay or GPU time enters either measurement. */
#include "internal.h" /* Work compiler internals from the selected revision. */
#include "compiler/plan.h"
#include "lifetimes.h"
#include "plan_inputs.h"
#include <inttypes.h>
#include <stdio.h>
#include <time.h>
#ifdef VRX_SPACE
#include <SDL3/SDL_stdinc.h>
#include "../gpu/graph/space.h"
#endif

enum { PACKETS = 4096,
	RUN        = 128,
	LIMIT      = 127,
	CELLS      = 1024 };

/* Rerun the same range queries without compiling the cell plan between
 * samples. Keep it for the source and lifetime checks on every trial. */
#ifdef VRX_ISOLATED_RANGES
enum { KEEP_CELLS = 1 };
#else
enum { KEEP_CELLS = 0 };
#endif

#ifdef VRX_SPACE
enum { SAMPLES  = 1,
	FIRST_TRIAL = 0 };
static uint64_t begin(void)
{
	tracing = true;
	return 0;
}
static void finish(uint64_t start, const char *path, unsigned n, int trial)
{
	tracing = false;
	assert(!start && !trial);
	printf("%s %u ", path, n);
	space_report(true);
}
#else
enum { SAMPLES  = 101,
	FIRST_TRIAL = -1 };
static uint64_t begin(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_MONOTONIC, &t));
	return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void finish(uint64_t start, const char *path, unsigned n, int trial)
{
	uint64_t end = begin();
	if (trial >= 0)
		printf("%s,%u,%d,%" PRIu64 "\n", path, n, trial, end - start);
}
#endif

static work_support classify(const void *context, const work_operation *op)
{
	(void)context;
	return (work_support){true, *(const unsigned *)op->function};
}

static work_location locate(const void *context, work_id version, size_t cell)
{
	(void)context;
	assert(version == 1 || version == 2);
	return (work_location){1, 4 * cell};
}

static bool valid(const work_operation *op)
{
	return op->function && op->record_count == 1 && op->write_count + op->records->read_count == 1;
}

/* P writes the entire first version. A observes it before U patches
 * the central half in place. L and exit read the entire child. IDs
 * oppose the only safe order. Both products must report the same source
 * intervals, including both inherited gaps and A's last use. */
static void regions(unsigned n, bool reverse)
{
	size_t cells[CELLS];
	for (unsigned i = 0; i < n; ++i)
		cells[i] = i;
	const work_region    all = {cells, n}, middle = {cells + n / 4, n / 2};
	const work_version   versions[] = {{.id = 1, .extent = n}, {.id = 2, .extent = n, .parent = 1}};
	const work_write     writes[]   = {{1, all, all}, {2, middle, middle}};
	const work_read      reads[]    = {{1, all}, {2, all}};
	const work_record    records[]  = {{0}, {.reads = reads, .read_count = 1}, {.reads = reads + 1, .read_count = 1}};
	const unsigned       classes[]  = {1, 2, 3, 4};
	const work_operation ops[]      = {
    {.id = 4, .function = classes, .records = records, .record_count = 1, .writes = writes, .write_count = 1},
    {.id = 3, .function = classes + 1, .records = records + 1, .record_count = 1, .events = classes + 1, .event_count = 1},
    {.id = 2, .function = classes + 2, .records = records, .record_count = 1, .writes = writes + 1, .write_count = 1},
    {.id = 1, .function = classes + 3, .records = records + 2, .record_count = 1, .events = classes + 3, .event_count = 1}};
	const work_output  output  = {1, reads[1]};
	const work_program program = {.versions = versions, .version_count = 2, .operations = ops, .operation_count = 4, .outputs = &output, .output_count = 1, .valid = valid};
	const work_profile profile = {.capacity = 1, .binding_supported = true, .classify = classify};

	vrx_version_t v[]   = {plan_buffer(1, 1, 4 * n, VRX_PRODUCED), plan_buffer(2, 1, 4 * n, VRX_PRODUCED)};
	v[1].previous       = 1;
	vrx_access_t uses[] = {plan_device(1, false, VRX_WRITE), plan_device(1, false, VRX_READ),
	plan_device(2, false, VRX_WRITE), plan_device(2, false, VRX_READ)};
	uses[2].range       = plan_range(n, 2 * n);
	vrx_work_t groups[4];
	for (unsigned i = 0; i < 4; ++i)
		groups[i] = (vrx_work_t){.id = 4 - i, .kind = VRX_WORK_COMPUTE, .observable = i % 2, .accesses = uses + i, .access_count = 1};
	const vrx_root_t         root = {VRX_ROOT_EXPORT, 2};
	const vrx_logical_desc_t desc = {.versions = v, .version_count = 2, .work = groups, .work_count = 4, .roots = &root, .root_count = 1};
	work_plan                p;
	for (int trial = FIRST_TRIAL; trial < SAMPLES; ++trial) {
		vrx_logical_t *l = NULL;
		vrx_graph_t   *g = NULL;
		for (unsigned i = 0; i < 2; ++i) {
			if (i == (unsigned)reverse) {
				if (KEEP_CELLS && trial != FIRST_TRIAL)
					continue;
				uint64_t        t      = begin();
				work_diagnostic result = work_compile(&program, (work_binding){.locate = locate}, profile, &p);
				finish(t, "cells", n, trial);
				assert(result.status == WORK_OK);
			} else {
				uint64_t t = begin();
				l          = vrx_logical_build(&desc);
				g          = vrx_graph_build(l);
				finish(t, "ranges", n, trial);
			}
		}
		assert(g && p.step_count == 4 && g->live_count == 4 && p.source_count == n + n / 2 && p.batch_count == 4);
		for (unsigned i = 0; i < 4; ++i)
			assert(p.steps[i].operation->id == 4 - i && g->schedule[i]->work->id == 4 - i);
		for (unsigned i = 0; i < n; ++i) {
			bool        patch = i >= n / 4 && i < 3 * n / 4;
			work_source old = p.sources[p.steps[1].reads[i]], last = p.sources[p.steps[3].reads[i]];
			assert(old.version->id == 1 && old.cell == i && old.first == 2 && old.last == (patch ? 3 : 9));
			assert(last.version->id == (patch ? 2 : 1) && last.cell == i && last.first == (patch ? 6 : 2) && last.last == 9);
			assert(p.outputs[0].reads[i] == p.steps[3].reads[i]);
			check_bytes(g, 1, 4 * i, 4, 1, patch ? 2 : 5);
			check_bytes(g, 2, 4 * i, 4, patch ? 3 : 0, patch ? 5 : 0);
		}
		if (!KEEP_CELLS || trial + 1 == SAMPLES)
			work_plan_fini(&p);
		vrx_graph_free(g);
		vrx_logical_free(l);
	}
}

static bool valid_batch_event(const work_operation *op)
{
	return op->event_count == 1 && op->events == op->function;
}

/* Already ordered inputs, all cuts permitted. Change class every RUN
 * packets. LIMIT forces both whole-packet and within-packet boundaries. */
static void batches(unsigned count, bool reverse)
{
	static struct {
		vrx_packet_t         header;
		vrx_indexed_packet_t draw;
	} packets[PACKETS];
	static vrx_entry_t    entries[PACKETS];
	static work_operation ops[PACKETS];
	static unsigned       classes[PACKETS];
	static work_record    records[PACKETS * 17];
	for (unsigned i = 0; i < PACKETS; ++i) {
		classes[i]        = i / RUN;
		packets[i].header = (vrx_packet_t){.tag = VRX_INDEXED, .material = classes[i], .sequence = i};
		packets[i].draw   = (vrx_indexed_packet_t){.geometry = {.vertices = {{1}, 0, 60}, .indices = {{2}, 0, 6}, .vertex_stride = 20, .index_format = VRX_INDEX_U16, .count = 3},
		  .instance_owner                                    = 1,
		  .instance_offset                                   = i * count * 64,
		  .instance_bytes                                    = count * 64,
		  .instance_count                                    = count,
		  .flags                                             = VRX_GCMD_INDEXED_BATCHABLE};
		entries[i]        = (vrx_entry_t){.packet = &packets[i].header, .key = ((uint64_t)classes[i] << 32) | i};
		for (unsigned j = 0; j < count; ++j)
			records[i * count + j] = (work_record){.ordinal = j, .split_after = j + 1 < count};
		ops[i] = (work_operation){.id = i + 1, .function = classes + i, .events = classes + i, .event_count = 1, .records = records + i * count, .record_count = count};
	}
	const work_profile       profile = {.capacity = LIMIT, .binding_supported = true, .carry_snapshot = true, .classify = classify};
	const vrx_batch_limits_t limits  = {LIMIT, UINT32_MAX, true};
	const work_program       program = {.operations = ops, .operation_count = PACKETS, .valid = valid_batch_event};
	work_build               work    = {0};
	/* Prepare the fixed order once. Each sample scores, allocates and
	 * emits from that order, with no adjacent exchange. */
	assert(work_prepare_schedule(&work, &program, (work_binding){0}, profile));
	vrx_entry_t scratch = {.interval = {PACKETS, count == 1}};
	for (int trial = FIRST_TRIAL; trial < SAMPLES; ++trial) {
		vrx_phase_plan_t phase = {.entries = entries, .scratch = &scratch, .count = PACKETS};
		for (unsigned i = 0; i < 2; ++i) {
			if (i == (unsigned)reverse) {
				uint64_t t = begin();
				size_t   n;
				assert(work_partition(&work, profile, INITIAL, 0, &n));
				work.plan.batches = calloc(n, sizeof(*work.plan.batches));
				assert(work.plan.batches);
				bool ok = work_partition(&work, profile, EMIT, 0, &work.plan.batch_count);
				finish(t, "records", count, trial);
				assert(ok && work.plan.batch_count == n);
			} else {
				uint64_t t  = begin();
				bool     ok = vrx_batch_phase(&phase, limits);
				finish(t, "packets", count, trial);
				assert(ok);
			}
		}
		assert(phase.used == work.plan.batch_count);
		size_t pos = 0;
		for (size_t i = 0; i < phase.used; ++i) {
			vrx_batch_t b    = phase.batches[i];
			work_batch  a    = work.plan.batches[i];
			size_t      left = RUN * count - pos % (RUN * count);
			assert(a.first == pos && a.count == (left > LIMIT ? LIMIT : left) && a.batch_class == pos / (count * RUN));
			assert(b.first == pos / count && b.skip == pos % count && b.instances == a.count);
			pos += a.count;
			assert(b.end == (pos + count - 1) / count);
		}
		assert(pos == PACKETS * count);
		free(phase.batches);
		free(work.plan.batches);
		work.plan.batches = NULL;
	}
	work_plan discarded;
	work_finish(&work, profile, NULL, &discarded);
}

int main(int argc, char **argv)
{
	(void)argv;
	bool reverse = argc == 2;
#ifndef VRX_SPACE
	puts("path,width,trial,ns");
#endif
	for (unsigned n = 4; n <= CELLS; n *= 4)
		regions(n, reverse);
	if (!KEEP_CELLS) {
		batches(1, reverse);
		batches(17, reverse);
	}
}
