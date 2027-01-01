/* Faults change copies of the Vulkan recording, never the T2 input,
 * validation snapshot or feasible answers. */
#include "recording.h"
#include <inttypes.h>

static unsigned streams, runs, arguments, sync_faults, redundant, reordered, recut;

static void accept(const Recording *r, const Fixture *f)
{
	Result result = inspect(r, f);
	if (result.error)
		fprintf(stderr, "Vulkan correctness at command %u: %s\n", result.at, result.error);
	CHECK(!result.error);
	Difference d = result.excess;
	if (d.field)
		fprintf(stderr, "Vulkan efficiency: %s expected=%" PRIu64 " observed=%" PRIu64 "\n", d.field, d.expected, d.observed);
	CHECK(!d.field);
}

static void reject(const Recording *r, const Fixture *f, const char *why)
{
	Result result = inspect(r, f);
	if (!result.error || strcmp(result.error, why))
		fprintf(stderr, "Fault expected '%s', observed '%s' at %u\n", why, result.error ? result.error : "legal", result.at);
	CHECK(result.error && !strcmp(result.error, why) && !result.excess.field);
	++arguments;
}

static unsigned find(Kind kind, unsigned skip)
{
	for (unsigned i = 0; i < recording.count; ++i)
		if (recording.calls[i].kind == kind && !skip--)
			return i;
	CHECK(false);
	return 0;
}

/* Suppress a single scope in the selected interval so another covering
 * dependency cannot accidentally make the altered recording legal. */
static void weaken(const Fixture *f, unsigned from, VkPipelineStageFlags src, VkAccessFlags dst, const char *why)
{
	Recording altered = recording;
	for (unsigned i = from; i < altered.count; ++i) {
		Call *c = &altered.calls[i];
		if (c->kind == BARRIER) {
			c->barrier.from &= ~src;
			c->barrier.accesses &= ~dst;
		}
	}
	Result result = inspect(&altered, f);
	CHECK(result.error && !strcmp(result.error, why));
	++sync_faults;
}

/* A barrier recorded before the producer cannot publish the new bytes.
 * Remove the dependencies after that producer and retain all earlier ones. */
static void omit_after(const Fixture *f, unsigned producer)
{
	Recording altered = recording;
	altered.count     = producer + 1;
	for (unsigned i = producer + 1; i < recording.count; ++i)
		if (recording.calls[i].kind != BARRIER)
			altered.calls[altered.count++] = recording.calls[i];
	Result result = inspect(&altered, f);
	CHECK(result.error && !strcmp(result.error, "write before read"));
	++sync_faults;
}

static void run_controls(const Fixture *f)
{
	unsigned  at      = find(f->mode == VRX_INDIRECT_COUNTED ? INDIRECT_COUNT : INDIRECT, f->mode == VRX_INDIRECT_INDIVIDUAL ? 2 : 0);
	Recording altered = recording;
	Indirect *a       = &altered.calls[at].indirect;
	a->offset += 4;
	reject(&altered, f, "indirect arguments");
	altered = recording;
	a->stride += 4;
	reject(&altered, f, "indirect arguments");
	altered = recording;
	++a->capacity;
	reject(&altered, f, "indirect arguments");
	if (f->mode == VRX_INDIRECT_COUNTED) {
		altered = recording;
		a->count_offset += 4; /* Valid record count instead of command count. */
		reject(&altered, f, "indirect arguments");
		altered         = recording;
		a->count_buffer = RECORDS;
		reject(&altered, f, "indirect arguments");
	}
	altered                         = recording;
	unsigned storage                = altered.calls[find(STORAGE_SET, 0)].sets.ids[0];
	altered.sets[storage][1].buffer = FRAME;
	reject(&altered, f, "effective binding");
	omit_after(f, find(DISPATCH, 0));
	weaken(f, 0, 0, VK_ACCESS_INDIRECT_COMMAND_READ_BIT, "write before read");
	/* Keep the indirect read covered but hide the generated records. */
	weaken(f, find(DISPATCH, 0) + 1, 0, VK_ACCESS_SHADER_READ_BIT, "write before read");
}

/* Resolve the dynamic offset at this draw, including a bind that sets
 * storage and uniforms together. */
static void set_span(Recording *r, unsigned draw, unsigned first, unsigned instances)
{
	unsigned at                     = find(DRAW, draw);
	r->calls[at].draw.instanceCount = instances;
	while (at) {
		const Call *bind = r->calls + --at;
		if (bind->kind == UNIFORM_SET || (bind->kind == STORAGE_SET && bind->sets.ids[1])) {
			uint32_t base = PAYLOAD_BYTES / 16 + first;
			memcpy(r->uniforms + bind->sets.dynamic, &base, sizeof base);
			return;
		}
	}
	CHECK(false);
}

static void draw_controls(const Fixture *f)
{
	Recording altered = recording;
	unsigned  vertex  = find(VERTICES_BIND, 0);
	altered.calls[vertex].bind.offset ^= TRIANGLE;
	reject(&altered, f, "effective binding");
	altered = recording;
	++altered.calls[find(DRAW, 0)].draw.firstInstance;
	reject(&altered, f, "draw arguments");

	/* Interchanging independent binds must leave effective state intact. */
	unsigned index        = find(INDICES_BIND, 0);
	altered               = recording;
	altered.calls[index]  = recording.calls[vertex];
	altered.calls[vertex] = recording.calls[index];
	accept(&altered, f);

	/* Two independent owners can trade places, including their logical
	 * IDs. Their two equal-valued cells must still have distinct offsets. */
	if (f->profile->scenario == OWNERS) {
		altered        = recording;
		uint8_t *table = altered.staging + PAYLOAD_BYTES;
		memcpy(table, recording.staging + PAYLOAD_BYTES + 16, 16);
		memcpy(table + 16, recording.staging + PAYLOAD_BYTES, 16);
		accept(&altered, f);
		++reordered;

		/* Duplicate a required bind. Correctness still passes, and only
		 * the independent bound detects the extra call. */
		altered = recording;
		CHECK(altered.count < MAX_CALLS);
		memmove(altered.calls + vertex + 1, altered.calls + vertex, (altered.count - vertex) * sizeof(Call));
		++altered.count;
		Result result = inspect(&altered, f);
		CHECK(!result.error && result.excess.field && !strcmp(result.excess.field, "vertices"));
		CHECK(result.excess.expected == 1 && result.excess.observed == 2);
		++redundant;
	}

	/* Both five-input controls start with three compatible records.
	 * Exchange 2+1 and 1+2, moving the second base with the cut. */
	if (f->profile->scenario == MATERIALS && f->profile->mode == VRX_COMPILE_OPTIMIZED) {
		altered        = recording;
		unsigned first = 3 - recording.calls[find(DRAW, 0)].draw.instanceCount;
		set_span(&altered, 0, 0, first);
		set_span(&altered, 1, first, 3 - first);
		accept(&altered, f);
		++recut;
	}
	/* Three calls and four records still fit. Reference mode forbids
	 * putting the first record of packet two into packet one's call. */
	if (f->profile->scenario == SPLIT && f->profile->mode == VRX_COMPILE_REFERENCE) {
		altered = recording;
		set_span(&altered, 0, 0, 2);
		set_span(&altered, 1, 2, 1);
		set_span(&altered, 2, 3, 1);
		reject(&altered, f, "reference packet boundary");
	}
}

void check_recording(const Fixture *f)
{
	accept(&recording, f);
	if (f->mode) {
		++runs;
		run_controls(f);
		return;
	}
	++streams;
	if (!recording.count)
		return;

	unsigned first = find(COPY, 0);
	bool     draws = f->profile->scenario != WRITERS;
	if (draws) {
		/* Count actual API calls for paired builds. A storage bind
		 * can include the uniform set in the same call. */
		unsigned calls[INDIRECT_COUNT + 1] = {0};
		for (unsigned i = 0; i < recording.count; ++i)
			++calls[recording.calls[i].kind];
		printf("  Vulkan draws=%u pipeline=%u vertex=%u index=%u descriptors=%u\n",
		calls[DRAW], calls[PIPELINE], calls[VERTICES_BIND], calls[INDICES_BIND], calls[STORAGE_SET] + calls[UNIFORM_SET]);
		draw_controls(f);
		weaken(f, 0, 0, VK_ACCESS_SHADER_READ_BIT, "write before read");
	}
	for (unsigned i = first; i < recording.count; ++i) {
		const Call *c = recording.calls + i;
		if (c->kind != COPY || c->copy.src == STAGING)
			continue;
		Recording altered = recording;
		altered.calls[i].copy.region.srcOffset ^= f->profile->copy_size;
		reject(&altered, f, "copy range or order");
		weaken(f, 0, 0, VK_ACCESS_TRANSFER_READ_BIT, "write before read");
		weaken(f, 0, 0, VK_ACCESS_TRANSFER_WRITE_BIT, "write before overwrite");
		if (draws) {
			weaken(f, 0, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, "read before overwrite");
			omit_after(f, i);
		}
		break;
	}
}

void report_recordings(void)
{
	CHECK(streams && runs && arguments && sync_faults && redundant && reordered && recut);
	printf("Vulkan: %u compiler fixtures, %u indexed runs, %u equivalent orders and %u alternate cuts\n", streams, runs, reordered, recut);
	printf("Vulkan faults detected: %u arguments or bindings, %u dependencies, %u redundant binds (efficiency only)\n", arguments, sync_faults, redundant);
}
