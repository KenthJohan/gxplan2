/* One opaque interval or strict UI. Match the ID-observing controls'
 * matrices, logical sequence, geometry and physical instance limit. */
#include "scene.h"
#include "runs.h"

void grouping_init(SceneInput *s, const char *args)
{
	unsigned method, order;
	REQUIRE(sscanf(args, "%u-%u-%u-%u", &method, &order, &s->materials, &s->cap) == 4);
	s->method = method;
	s->order  = order;
	REQUIRE(!s->controls.indirect && !s->binned && s->materials && s->materials <= MATERIALS);
	REQUIRE(order == HASH || order == SORTED);
	REQUIRE(!s->controls.workers || (s->controls.workers == 4 && order == SORTED && !s->controls.recording));
	if (!logical(s) || method == ORDINARY) {
		REQUIRE(method == ORDINARY || (!s->resident && method == RUNS));
		return;
	}
	REQUIRE(method == SINGLE_HEADERS || (order == HASH ? method == COMPACT : method == LINEAR));
	unsigned n = s->count * (s->controls.workers ? 2 : 1);
	s->scratch = n * sizeof(Member);
	s->members = malloc(s->scratch);
	REQUIRE(s->members);
	if (order == HASH) {
		REQUIRE(s->kind == VARIED);
		s->counts = malloc(s->materials * sizeof(unsigned));
		s->cursor = malloc(s->materials * sizeof(unsigned));
		REQUIRE(s->counts && s->cursor);
		s->scratch += 2 * s->materials * sizeof(unsigned);
	}
}

typedef struct {
	const SceneInput         *s;
	vrx_frame_t              *frame;
	const vrx_buffer_slice_t *geometry;
	vrx_gring_slice_t         matrices;
} Job;

/* One ordinary packet or one run. The state and slice bounds are the
 * same for the singleton and many-member run controls. */
static void record(const Job *job, vrx_encoder_t e, unsigned rank, Binding b, const Member *members, unsigned n)
{
	const SceneInput *s     = job->s;
	unsigned          first = members ? 0 : rank, count = members ? s->count : 1;
	uint32_t          flags = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE;
	vrx_draw_t        meta  = {.material = b.material, .sequence = rank};
	if (s->controls.recording) {
		vrx_version_id_t    sample = SAMPLE_BASE + b.material;
		vrx_graph_indexed_t g      = {.id = 1, .bindings = {.slots.material = b.material, .sequence = rank, .samples = &sample, .sample_count = 1}, .mesh = {VERTEX_DATA, INDEX_DATA}, .instances = MATRICES, .vertex_range = {3 * b.mesh, 3}, .index_range = {3 * b.mesh, 3}, .instance_range = {first, count}, .flags = flags};
		REQUIRE(members ? vrx_graph_draw_run(e, &g, (RunInput){members, n, s->order == HASH}) : vrx_graph_draw_indexed(e, &g));
	} else {
		const vrx_buffer_slice_t *geometry = job->geometry;
		vrx_gring_slice_t         m        = job->matrices;
		vrx_gcmd_indexed_t        cmd      = {
		            .geometry       = {.vertices = {geometry[0].buffer, geometry[0].byte_offset + 60 * b.mesh, 60},
		                  .indices               = {geometry[1].buffer, geometry[1].byte_offset + 6 * b.mesh, 6},
		                  .vertex_stride         = 20,
		                  .index_format          = VRX_INDEX_U16,
		                  .count                 = 3},
		            .instances      = {m.destination.buffer, m.destination.byte_offset + first * 64, count * 64},
		            .instance_owner = m.instance_owner,
		            .instance_count = count,
		            .flags          = flags};
		REQUIRE(members ? vrx_encoder_run(e, meta, &cmd, (RunInput){members, n, s->order == HASH}) : vrx_encoder_indexed(e, meta, &cmd));
	}
}

static bool produce(void *arg, unsigned w)
{
	const Job        *job   = arg;
	const SceneInput *s     = job->s;
	unsigned          lanes = s->pool ? s->controls.workers : 1;
	if (s->method == ORDINARY) {
		vrx_encoder_t e = vrx_frame_encoder(job->frame, w);
		for (unsigned j = w; j < s->count; j += lanes)
			record(job, e, j, s->items[j].binding, NULL, 1);
	} else {
		Member *dst = (Member *)s->members + (s->count / lanes) * w;
		for (unsigned j = w; j < s->count; j += lanes)
			*dst++ = (Member){j, j, 1};
	}
	return true;
}

void compact_record(const SceneInput *s, vrx_frame_t *frame, const vrx_buffer_slice_t *geometry, vrx_gring_slice_t matrices, Observation *o)
{
	Job      job     = {s, frame, geometry, matrices};
	Member  *members = s->members;
	uint64_t start   = SDL_GetTicksNS();
	if (s->pool) {
		unsigned lanes = s->controls.workers;
		REQUIRE(!(s->count % lanes));
		join_batch(launch(s->pool, lanes, produce, &job));
		if (s->method == ORDINARY)
			return;
		/* Interleaved lanes cannot be concatenated. Each producer owns
		 * exactly one residue class. Verify every rank during merge. */
		uint64_t joined = SDL_GetTicksNS();
		o->counting     = joined - start;
		start           = joined;
		Member *dst     = members + s->count;
		for (unsigned j = 0; j < s->count; ++j) {
			Member m = members[(j % lanes) * (s->count / lanes) + j / lanes];
			REQUIRE(m.sequence == j);
			dst[j] = m;
		}
		members = dst;
	} else if (s->method == ORDINARY || s->order == SORTED) {
		REQUIRE(produce(&job, 0));
		if (s->method == ORDINARY)
			return;
	} else {
		memset(s->counts, 0, s->materials * sizeof(unsigned));
		for (unsigned i = 0; i < s->count; ++i)
			++s->counts[s->items[i].binding.material];
		unsigned at = 0;
		for (unsigned i = 0; i < s->materials; ++i) {
			s->cursor[i] = at;
			at += s->counts[i];
		}
		uint64_t counted = SDL_GetTicksNS();
		o->counting      = counted - start;
		start            = counted;
		for (unsigned j = 0; j < s->count; ++j)
			members[s->cursor[s->items[j].binding.material]++] = (Member){j, j, 1};
	}
	o->scatter      = SDL_GetTicksNS() - start;
	vrx_encoder_t e = vrx_frame_encoder(frame, 0);
	for (unsigned i = 0; i < s->count;) {
		Binding  b   = s->items[members[i].first].binding;
		unsigned end = i + 1;
		while (s->method != SINGLE_HEADERS && end < s->count) {
			Binding next = s->items[members[end].first].binding;
			if (next.mesh != b.mesh || next.material != b.material)
				break;
			++end;
		}
		record(&job, e, i, b, members + i, end - i);
		i = end;
	}
}
