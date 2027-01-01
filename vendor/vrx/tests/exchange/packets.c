/* Native phase controls outside the capacity-two command matrix. */
#include "../support/packet_phase.h"
#include <string.h>

/* The batch array grows by realloc. The private merge owns two runs
 * in one temporary request and frees them before the next interval. */
static size_t requests, peak;
static void  *live;
static bool   exhaust;

void *__real_malloc(size_t);
void *__wrap_malloc(size_t bytes)
{
	assert(!live);
	++requests;
	if (bytes > peak)
		peak = bytes;
	if (!exhaust)
		live = __real_malloc(bytes);
	return live;
}

void __real_free(void *);
void __wrap_free(void *ptr)
{
	if (ptr == live)
		live = NULL;
	__real_free(ptr);
}

enum { PRODUCTION,
	EXCHANGE,
	SELECT };
static unsigned policy;

/* Each change separates the middle packet from its two neighbours.
 * Under a missing class field the selector would miss the legal join.
 * X alone denies batching, while still permitting movement. */
static void vary(Packet *p, char key)
{
	switch (key) {
	case 'A':
		break;
	case 'B':
		p->draw.geometry.vertices.byte_offset = 60;
		break;
	case 'C':
		p->draw.geometry.vertices.byte_offset = 120;
		break;
	case 'V':
		++p->draw.geometry.vertices.buffer.id;
		break;
	case 'S':
		p->draw.geometry.vertices.byte_size += 20;
		break;
	case 'I':
		++p->draw.geometry.indices.buffer.id;
		break;
	case 'O':
		p->draw.geometry.indices.byte_offset = 6;
		break;
	case 'L':
		p->draw.geometry.indices.byte_size += 2;
		break;
	case 'W':
		p->draw.geometry.index_format = VRX_INDEX_U32;
		break;
	case 'N':
		++p->draw.geometry.count;
		break;
	case 'T':
		p->draw.geometry.vertex_stride = 24;
		break;
	case 'F':
		p->draw.flags |= VRX_GCMD_INDEXED_LOGICAL_IDS;
		break;
	case 'R':
		p->draw.instance_owner = VRX_RESIDENT_OWNER;
		break;
	case 'P':
		++p->header.pipeline;
		break;
	case 'M':
		++p->header.material;
		break;
	case 'X':
		p->draw.flags = 0;
		break;
	case 'E':
		p->header.flags |= VRX_SIDE_EFFECT;
		break;
	default:
		assert(false);
	}
}

static uint64_t key(const Packet *p)
{
	return (uint64_t)p->header.pipeline << 48 | (uint64_t)p->header.material << 32 | p->header.sequence;
}

/* Reverse worker order. Sequence numbers and exclusive batch ends
 * are single digits. All packets have one instance. */
static void check(unsigned limit, unsigned boundary, const char *word, const char *order, const char *ends,
unsigned merges, unsigned longest)
{
	Packet      packets[6];
	vrx_entry_t entries[6], scratch[6];
	unsigned    n = strlen(word);
	assert(n <= 6 && strlen(order) == n);
	for (unsigned i = 0; i < n; ++i) {
		unsigned id                                = i + 1;
		packets[i]                                 = indexed(id, 0, 1);
		packets[i].draw.geometry.indices.byte_size = 12;
		packets[i].header.flags                    = id == boundary ? VRX_BOUNDARY_BEFORE : 0;
		packets[i].draw.instance_owner             = id;
		vary(packets + i, word[i]);
		entries[n - id] = (vrx_entry_t){.packet = &packets[i].header, .key = key(&packets[i])};
	}
	vrx_phase_plan_t     phase    = {.entries = entries, .scratch = scratch, .count = n, .order = VRX_PHASE_UNORDERED};
	vrx_upload_plan_t    uploads  = {.limits.storage_bytes = n * sizeof(vrx_instance_record_t)};
	const vrx_snapshot_t snapshot = {.uploads = &uploads, .device.max_instances = limit};
	const vrx_inputs_t   inputs   = {.snapshot = &snapshot, .mode = VRX_COMPILE_OPTIMIZED, .has_boundaries = boundary || strchr(word, 'E')};
	assert(vrx_order_phase(&phase, &inputs));
	for (unsigned i = 0; i < n; ++i)
		assert(phase.entries[i].packet == &packets[i].header);
	allocations = requests = peak = 0;
	assert(vrx_batch_phase(&phase, &inputs));
	assert(!live && requests == (policy == SELECT ? merges : 0));
	assert(peak == (policy == SELECT ? 2 * longest * sizeof(vrx_entry_t) : 0));
	assert(phase.used == strlen(ends) && phase.tables == phase.used);
	assert(phase.table_bytes == uploads.limits.storage_bytes && allocations == 1);
	for (unsigned i = 0; i < n; ++i) {
		unsigned id = order[i] - '0';
		assert(phase.entries[i].packet == &packets[id - 1].header && phase.entries[i].key == key(&packets[id - 1]));
	}
	for (unsigned i = 0, first = 0; i < phase.used; ++i) {
		vrx_batch_t batch = phase.batches[i];
		assert(batch.first == first && !batch.skip && batch.end == (unsigned)(ends[i] - '0'));
		assert(batch.instances == batch.end - first);
		first = batch.end;
	}
	printf("%s limit=%u boundary=%u order=%s ends=%s allocations=%u retained=%zu B scratch_calls=%zu peak=%zu B\n",
	word, limit, boundary, order, ends, allocations, phase.capacity * sizeof(*phase.batches), requests, peak);

	/* Errors abort selection. Retry from production order without
	 * growing the retained output array again. */
	allocations = 0;
	if (requests) {
		assert(vrx_order_phase(&phase, &inputs));
		exhaust = true;
		assert(!vrx_batch_phase(&phase, &inputs));
		exhaust = false;
		/* Counting the original before the failed first merge must
		 * leave both production order and retained accounting intact. */
		assert(phase.used == strlen(ends) && phase.tables == phase.used);
		assert(phase.table_bytes == uploads.limits.storage_bytes && !live);
		for (unsigned i = 0; i < n; ++i)
			assert(phase.entries[i].packet == &packets[i].header);
	}
	assert(vrx_order_phase(&phase, &inputs));
	--uploads.limits.storage_bytes;
	assert(!vrx_batch_phase(&phase, &inputs));
	if (policy == EXCHANGE && !inputs.has_boundaries) {
		/* The single interval failed during scoring, before emission. */
		assert(phase.used == strlen(ends) && phase.table_bytes == uploads.limits.storage_bytes + 1);
		for (unsigned i = 0; i < n; ++i)
			assert(phase.entries[i].packet == &packets[i].header);
	}
	++uploads.limits.storage_bytes;
	assert(vrx_order_phase(&phase, &inputs));
	assert(vrx_batch_phase(&phase, &inputs) && !allocations && !live);
	assert(phase.used == strlen(ends) && phase.table_bytes == uploads.limits.storage_bytes);
	free(phase.batches);
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	if (!strcmp(argv[1], "select"))
		policy = SELECT;
	else if (!strcmp(argv[1], "exchange"))
		policy = EXCHANGE;
	else
		assert(!strcmp(argv[1], "production"));
	puts(argv[1]);

	/* Expected order and exclusive ends for production, exchange and
	 * selection. Use the same expectations for each changed field. */
	const char *orders[] = {"123", "213", "132"};
	const char *ends[]   = {"123", "13", "23"};
	for (const char *k = "BVSIOLWNTFR"; *k; ++k) {
		char word[] = "ABA";
		word[1]     = *k;
		check(2, 0, word, orders[policy], ends[policy], 1, 3);
	}
	/* A different state with the same geometry must stay a separate
	 * class, even though its offset sorts ahead of B's. */
	for (const char *k = "PM"; *k; ++k) {
		const char *state_orders[] = {"1234", "2134", "1324"};
		const char *state_ends[]   = {"1234", "134", "234"};
		char        word[]         = "ABAP";
		word[3]                    = *k;
		check(2, 0, word, state_orders[policy], state_ends[policy], 1, 4);
	}

	static const struct {
		unsigned    limit, boundary;
		const char *word, *order[3], *ends[3];
		unsigned    merges, longest;
	} cases[] = {
	{1, 0, "ABA", {"123", "123", "123"}, {"123", "123", "123"}, 0, 0},
	{2, 0, "AXA", {"123", "213", "213"}, {"123", "13", "13"}, 0, 0},
	{2, 0, "AEA", {"123", "123", "123"}, {"123", "123", "123"}, 0, 0},
	{2, 0, "BAC", {"123", "123", "123"}, {"123", "123", "123"}, 1, 3}, /* Inverted but tied. */
	{2, 0, "ABCA", {"1234", "1234", "1423"}, {"1234", "1234", "234"}, 1, 4},
	{2, 2, "ABA", {"123", "123", "123"}, {"123", "123", "123"}, 0, 0},
	/* A | B A B becomes A | A B B. The marked B moves, the cut stays. */
	{2, 2, "ABAB", {"1234", "1324", "1324"}, {"1234", "124", "124"}, 1, 3},
	{2, 4, "ABAABA", {"123456", "213546", "132465"}, {"123456", "1346", "2356"}, 2, 3},
	{4, 0, "ABAABA", {"123456", "213456", "134625"}, {"12456", "1456", "46"}, 1, 6}};
	for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i)
		check(cases[i].limit, cases[i].boundary, cases[i].word, cases[i].order[policy],
		cases[i].ends[policy], cases[i].merges, cases[i].longest);
	return 0;
}
