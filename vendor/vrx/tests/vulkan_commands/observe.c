/* Match the native calls to any feasible order and partition of the input.
 * The only compiler-produced data read here are the bytes the API copied
 * from the mapped staging buffer. */
#include "dependencies.h"

typedef struct {
	const RefStep *step;
	unsigned       local, pass;
} Item;

typedef struct {
	unsigned draws, passes, uploads, copies;
	unsigned pipelines, vertices, indices, storage_sets, uniform_sets;
	unsigned compute_pipelines, compute_sets;
} Costs;

typedef struct {
	Item     items[REF_TOTAL];
	unsigned count, bytes;
	Costs    limit;
} Expected;

static Expected expected(const Fixture *f, const RefOrder *order)
{
	if (f->mode) {
		Costs limit = {.draws = f->mode == VRX_INDIRECT_INDIVIDUAL ? SLOTS : 1, .passes = 1, .pipelines = 1, .vertices = 1, .indices = 1, .storage_sets = 1, .uniform_sets = 1, .uploads = 1, .compute_pipelines = 1, .compute_sets = 1};
		return (Expected){.limit = limit, .bytes = CANDIDATES * STRIDE};
	}

	Counts   b    = bounds(order, f->answers->minimum, f->profile);
	Expected e    = {.bytes = b.entry_bytes + b.table_bytes,
	   .limit               = {.draws = b.draws, .passes = b.passes, .uploads = b.uploads, .copies = b.copies, .pipelines = b.pipeline_binds, .vertices = b.vertex_binds, .indices = b.index_binds, .storage_sets = b.table_binds, .uniform_sets = b.pushes}};
	unsigned pass = 0, group = UINT32_MAX;
	for (int i = 0; i < order->trace.nsteps; ++i) {
		const RefStep *s = &order->trace.run[i].step;
		if (s->function == REF_MAXIMUM) {
			/* The low bit denotes continuation of the stored color. */
			if (group != s->parameter[3] / 2 && !(s->parameter[3] & 1))
				++pass;
			group = s->parameter[3] / 2;
		}
		for (int j = 0; j < s->nrecords; ++j) {
			CHECK(e.count < REF_TOTAL);
			e.items[e.count++] = (Item){s, j, pass};
		}
	}
	return e;
}

typedef struct {
	const Call *vertex, *index, *uniform, *storage, *compute;
	unsigned    pipeline;
	bool        viewport, scissor, producer, dispatched;
	enum { OUTSIDE,
		READY,
		INSIDE,
		READBACK } pass;
	unsigned draws_at_begin;
	bool     uploaded[ARENA];
	unsigned bytes, position, cuts, instances;
	Costs    cost;
	History  history;
} State;

static bool storage(Range r, Buffer buffer, unsigned end)
{
	return r.buffer == buffer && !r.offset && r.size >= end;
}

static const uint8_t *uniform(const Recording *r, const Call *bind, unsigned set, unsigned bytes)
{
	Range    desc = r->sets[bind->sets.ids[set]][0];
	unsigned at   = bind->sets.dynamic;
	if (desc.buffer != UNIFORMS || desc.offset || desc.size != bytes || at % ALIGNMENT || at > sizeof r->uniforms - bytes)
		return NULL;
	return r->uniforms + at;
}

static bool graphics(const Recording *r, const State *s, unsigned pipeline, unsigned vertex, unsigned index,
Buffer records, unsigned base, unsigned end)
{
	if (!s->viewport || !s->scissor || s->pipeline != pipeline || !s->vertex || !s->index || !s->storage || !s->uniform)
		return false;
	const Range   *set  = r->sets[s->storage->sets.ids[0]];
	const uint8_t *data = uniform(r, s->uniform, s->uniform->kind == STORAGE_SET, 64);
	uint32_t       actual;
	if (!data)
		return false;
	memcpy(&actual, data, sizeof actual);
	return s->vertex->bind.buffer == VERTEX && s->vertex->bind.offset == vertex &&
	       s->index->bind.buffer == INDEX && s->index->bind.offset == index && s->index->bind.type == VK_INDEX_TYPE_UINT16 &&
	       storage(set[0], FRAME, records == RECORDS ? CANDIDATES * STRIDE : PAYLOAD_BYTES) &&
	       storage(set[1], records, end) && actual == base;
}

static bool dispatch(const Recording *r, const Call *cmd, State *s, unsigned at)
{
	if (!s->producer || !s->compute || s->dispatched || s->bytes != CANDIDATES * STRIDE ||
	    cmd->groups[0] != CANDIDATES || cmd->groups[1] != 1 || cmd->groups[2] != 1)
		return false;
	const uint32_t *sets     = s->compute->sets.ids;
	const Range     ranges[] = {{FRAME, 0, CANDIDATES * STRIDE}, {ARGUMENTS, COUNT_AT, ARG_BYTES}, {OVERFLOW, FLAG_AT, 8}, {RECORDS, RECORD_AT, RECORD_BYTES}};
	const uint8_t  *data     = uniform(r, s->compute, 2, 32);
	if (!data)
		return false;
	uint32_t words[8];
	memcpy(words, data, sizeof words);
	for (unsigned i = 0; i < 4; ++i) {
		Range bound = i ? r->sets[sets[1]][i - 1] : r->sets[sets[0]][0];
		Range want  = ranges[i];
		if (!storage(bound, want.buffer, want.offset + want.size) || words[i] != want.offset / 4 || words[i + 4] != want.size / 4)
			return false;
		use(&s->history, at, want, i ? COMPUTE_WRITE : COMPUTE_READ);
	}
	s->dispatched = true;
	return true;
}

static bool indirect(const Fixture *f, const Call *c, State *s, unsigned at)
{
	bool            counted  = f->mode == VRX_INDIRECT_COUNTED;
	unsigned        capacity = f->mode == VRX_INDIRECT_INDIVIDUAL ? 1 : SLOTS;
	unsigned        offset   = ARG_AT + s->cost.draws * capacity * ARG_STRIDE;
	const Indirect *a        = &c->indirect;
	if (!s->dispatched || !f->caps.indirect_first_instance || capacity > f->caps.max_indirect_draws ||
	    (c->kind == INDIRECT_COUNT) != counted || a->arguments != ARGUMENTS || a->offset != offset ||
	    a->capacity != capacity || a->stride != ARG_STRIDE)
		return false;
	if (counted) {
		if (!f->caps.indirect_count || a->count_buffer != ARGUMENTS || a->count_offset != COUNT_AT)
			return false;
		use(&s->history, at, (Range){a->count_buffer, a->count_offset, 4}, INDIRECT_READ);
	}
	use(&s->history, at, (Range){a->arguments, a->offset, a->capacity * a->stride}, INDIRECT_READ);
	use(&s->history, at, (Range){RECORDS, RECORD_AT, RECORD_BYTES}, VERTEX_READ);
	use(&s->history, at, (Range){FRAME, 0, CANDIDATES * STRIDE}, VERTEX_READ);
	return true;
}

static void cut_before(State *s)
{
	if (s->position)
		s->cuts |= 1u << (s->position - 1);
}

static const char *draw(const Recording *r, const Fixture *f, const Expected *e, State *s, unsigned at)
{
	VkDrawIndexedIndirectCommand d = r->calls[at].draw;
	if (!d.instanceCount || d.instanceCount > f->caps.max_instances_per_draw || d.instanceCount > e->count - s->position ||
	    d.firstIndex || d.vertexOffset || d.firstInstance || s->bytes != e->bytes)
		return "draw arguments";
	cut_before(s);
	unsigned start  = PAYLOAD_BYTES + 16 * s->instances;
	unsigned packet = f->profile->packet[e->items[s->position].step->name];
	for (unsigned i = 0; i < d.instanceCount; ++i) {
		Item           item = e->items[s->position];
		const RefStep *step = item.step;
		if (step->function != REF_MAXIMUM || d.indexCount != step->parameter[2] || item.pass != s->cost.passes)
			return "draw order or pass";
		if (f->profile->mode == VRX_COMPILE_REFERENCE && f->profile->packet[step->name] != packet)
			return "reference packet boundary";
		const RefRecord *record = step->record + item.local;
		/* The table has a fixed position in this fixture. Match its
		 * records before testing the geometry of this candidate order.
		 * graphics still requires the actual descriptors and base. */
		unsigned              address = start + i * 16;
		vrx_instance_record_t rec;
		CHECK(address <= ARENA - sizeof rec);
		memcpy(&rec, r->staging + address, sizeof rec);
		if (rec.sequence != (unsigned)step->name || rec.local_id != (unsigned)record->local || rec.byte_offset != record->constant || rec.reserved)
			return "instance selection";
		++s->position;
		unsigned vertex = __builtin_ctz(record->read[0].region) * TRIANGLE;
		if (!graphics(r, s, step->parameter[0], vertex, 0, FRAME, start / 16, start + d.instanceCount * 16))
			return "effective binding";
		use(&s->history, at, (Range){FRAME, address, 16}, VERTEX_READ);
		use(&s->history, at, (Range){FRAME, rec.byte_offset, STRIDE}, VERTEX_READ);
	}
	s->instances += d.instanceCount;
	return NULL;
}

/* Source and destination come from the reference selections. The shared
 * writers and the equal-valued patch deliberately hide wrong byte addresses. */
static bool copy(const Call *c, const Expected *e, State *s, unsigned at)
{
	VkBufferCopy region = c->copy.region;
	if (c->copy.src == STAGING) {
		if (c->copy.dst != FRAME || region.srcOffset != region.dstOffset || !region.size ||
		    (region.size | region.dstOffset) % 4 || region.dstOffset >= e->bytes || region.size > e->bytes - region.dstOffset)
			return false;
		for (unsigned j = region.dstOffset; j < region.dstOffset + region.size; ++j) {
			if (s->uploaded[j])
				return false;
			s->uploaded[j] = true;
		}
		s->bytes += region.size;
		++s->cost.uploads;
	} else {
		if (s->position >= e->count || s->bytes != e->bytes)
			return false;
		cut_before(s);
		const RefStep *step = e->items[s->position++].step;
		if (step->function != REF_ADD)
			return false;
		RefSelection src = step->record[0].read[0];
		RefWrite     dst = step->write[0];
		if (e->bytes) {
			if (c->copy.src != FRAME || c->copy.dst != FRAME || region.size != STRIDE ||
			    region.srcOffset != (REF_CELLS + (unsigned)__builtin_ctz(src.region)) * STRIDE ||
			    region.dstOffset != (unsigned)__builtin_ctz(dst.guaranteed) * STRIDE)
				return false;
		} else {
			static const Buffer allocation[] = {[SEED] = SEED_BUFFER, [P] = SHARED, [Q] = SHARED, [LEFT] = LEFT_BUFFER, [RIGHT] = RIGHT_BUFFER, [UNUSED] = UNUSED_BUFFER};
			if (c->copy.src != allocation[src.version] || c->copy.dst != allocation[dst.version] ||
			    region.srcOffset != 4u * __builtin_ctz(src.region) || region.dstOffset || region.size != 4)
				return false;
		}
		use(&s->history, at, (Range){c->copy.src, region.srcOffset, region.size}, COPY_READ);
		++s->cost.copies;
	}
	use(&s->history, at, (Range){c->copy.dst, region.dstOffset, region.size}, COPY_WRITE);
	return true;
}

/* Costs are evaluated only for a complete legal execution. Two T2 storage
 * bindings use one graphics set. A sampler-free material uses none. */
static Difference efficiency(const State *s, const Costs *limit)
{
#define BOUND(field)                  \
	if (s->cost.field > limit->field) \
		return (Difference) { #field, limit->field, s->cost.field }
	BOUND(draws);
	BOUND(pipelines);
	BOUND(vertices);
	BOUND(indices);
	BOUND(storage_sets);
	BOUND(uniform_sets);
	BOUND(compute_pipelines);
	BOUND(compute_sets);
	BOUND(uploads);
	BOUND(passes);
	BOUND(copies);
#undef BOUND
	return (Difference){0};
}

static Result match(const Recording *r, const Fixture *f, const RefOrder *order, const Expected *e, State *s)
{
	unsigned at = 0;
#define REQUIRE(condition, reason)                        \
	do {                                                  \
		if (!(condition))                                 \
			return (Result){.at = at, .error = (reason)}; \
	} while (0)
	for (; at < r->count; ++at) {
		const Call *c = r->calls + at;
		switch (c->kind) {
		case BARRIER:
			REQUIRE(s->pass != INSIDE, "barrier inside rendering");
			break;
		case TRANSITION:
			REQUIRE(s->pass == OUTSIDE && transition(&c->barrier, s->cost.passes == e->limit.passes), "image dependency");
			s->pass = s->cost.passes == e->limit.passes ? READBACK : READY;
			break;
		case BEGIN:
			REQUIRE(s->pass == READY, "begin rendering");
			s->pass = INSIDE;
			++s->cost.passes;
			s->draws_at_begin = s->cost.draws;
			break;
		case END:
			REQUIRE(s->pass == INSIDE && s->cost.draws > s->draws_at_begin, "end rendering");
			s->pass = OUTSIDE;
			break;
		case VIEWPORT:
			s->viewport = true;
			break;
		case SCISSOR:
			s->scissor = true;
			break;
		case COPY:
			REQUIRE(s->pass != INSIDE && copy(c, e, s, at), "copy range or order");
			break;
		case COMPUTE_PIPELINE:
			s->producer = true;
			++s->cost.compute_pipelines;
			break;
		case COMPUTE_SETS:
			s->compute = c;
			++s->cost.compute_sets;
			break;
		case DISPATCH:
			REQUIRE(f->mode && s->pass != INSIDE && dispatch(r, c, s, at), "dispatch");
			break;
		case PIPELINE:
			s->pipeline = c->pipeline;
			++s->cost.pipelines;
			break;
		case VERTICES_BIND:
			s->vertex = c;
			++s->cost.vertices;
			break;
		case INDICES_BIND:
			s->index = c;
			++s->cost.indices;
			break;
		case STORAGE_SET:
			s->storage = c;
			++s->cost.storage_sets;
			if (c->sets.ids[1]) {
				s->uniform = c;
				++s->cost.uniform_sets;
			}
			break;
		case UNIFORM_SET:
			s->uniform = c;
			++s->cost.uniform_sets;
			break;
		case DRAW: {
			REQUIRE(!f->mode && s->pass == INSIDE, "direct pass");
			const char *problem = draw(r, f, e, s, at);
			REQUIRE(!problem, problem);
			++s->cost.draws;
			break;
		}
		case INDIRECT:
		case INDIRECT_COUNT:
			REQUIRE(f->mode && s->pass == INSIDE && s->cost.passes == 1, "indirect pass");
			REQUIRE(graphics(r, s, 0, VERTEX_AT, INDEX_AT, RECORDS, RECORD_AT / 16, RECORD_AT + RECORD_BYTES), "effective binding");
			REQUIRE(indirect(f, c, s, at), "indirect arguments");
			++s->cost.draws;
			break;
		}
	}
	REQUIRE(e->count || f->mode || !r->count, "empty schedule");
	REQUIRE(s->cost.passes == e->limit.passes && s->pass == (e->limit.passes ? READBACK : OUTSIDE), "pass boundary");
	REQUIRE(s->bytes == e->bytes && s->position == e->count, "missing work");
	if (f->mode)
		REQUIRE(s->cost.draws == e->limit.draws, "indirect call count");
	else {
		REQUIRE(order->cuts[s->cuts] == REF_OK, "illegal partition");
		if (f->profile->mode == VRX_COMPILE_REFERENCE)
			REQUIRE(s->cost.draws == e->limit.draws, "reference draw count");
	}
#undef REQUIRE
	return (Result){0};
}

Result inspect(const Recording *r, const Fixture *f)
{
	Result   best    = {0};
	unsigned matched = 0;
	int      orders  = f->mode ? 1 : f->answers->logical;
	for (int i = 0; i < orders; ++i) {
		const RefOrder *order = f->mode ? NULL : f->answers->order + i;
		if (order && !order->partitions)
			continue;
		Expected e      = expected(f, order);
		State    s      = {.pipeline = UINT32_MAX};
		Result   result = match(r, f, order, &e, &s);
		if (result.error) {
			/* Two orders can fail at the same draw. Prefer the one
			 * matching more selected records, regardless of oracle order. */
			if (!best.error || result.at > best.at || (result.at == best.at && s.position > matched)) {
				best    = result;
				matched = s.position;
			}
			continue;
		}
		/* Once all selections and addresses match, the access history
		 * is fixed. Other permutations cannot supply a missing barrier. */
		result = dependencies(r, &s.history);
		if (!result.error)
			result.excess = efficiency(&s, &e.limit);
		return result;
	}
	CHECK(best.error);
	return best;
}
