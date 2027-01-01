/* Private producer for one work item, one typed array, one phase and no
 * effects. General interval and worker laws are tested in tests/grouping. */
#include "scene.h"
#ifndef VRX_BENCH_ISOLATED
#include "early.h"
#endif
#include "compiler/plan.h"
#include "recording/declarations.h"
#include "vrx_t2.h"
#include "grouping_vert.h"
const size_t grouping_size = sizeof grouping_vert;

static bool same(Binding a, Binding b)
{
	return a.mesh == b.mesh && a.material == b.material;
}

#ifndef VRX_BENCH_ISOLATED
static unsigned keys(const SceneInput *s)
{
	if (s->method == MESH_ORDER)
		return s->meshes;
	if (s->method == LINEAR || s->kind == PAINTER)
		return 0;
	return s->materials;
}

void grouping_init(SceneInput *s, const char *args)
{
	unsigned method, order;
	REQUIRE(sscanf(args, "%u-%u-%u-%u", &method, &order, &s->materials, &s->cap) == 4);
	REQUIRE(method <= BINS && order <= ABA && s->materials && s->materials <= MATERIALS);
	s->method = method;
	s->order  = order;
	REQUIRE(!s->controls.workers && !s->controls.indirect && s->binned == (method == BINS));
	REQUIRE(!s->binned || ((s->kind == VARIED && order != ABA) || s->kind == ROCKS));
	REQUIRE(method != MESH_ORDER || order == ABA);
	REQUIRE(order != ABA || (s->kind == VARIED && s->materials == 1 && (s->cap == 1 || s->cap == 2)));
	REQUIRE(s->kind != ROCKS || s->materials == TEXTURES);
	if (!logical(s) || method == ORDINARY)
		return;
	s->members = malloc(s->count * sizeof(EarlyMember));
	REQUIRE(s->members);
	unsigned n = keys(s);
	if (n) {
		s->cursor = malloc(n * sizeof(unsigned));
		s->counts = malloc(n * sizeof(unsigned));
		REQUIRE(s->cursor && s->counts);
	}
}

static unsigned key(const SceneInput *s, unsigned j)
{
	Binding b = s->items[j].binding;
	return s->method == MESH_ORDER ? b.mesh : b.material;
}

static void distribute(const SceneInput *s, EarlyMember *members, Observation *o)
{
	uint64_t start = SDL_GetTicksNS();
	unsigned n     = keys(s);
	if (n) {
		memset(s->counts, 0, n * sizeof(unsigned));
		for (unsigned j = 0; j < s->count; ++j)
			s->counts[key(s, j)]++;
		early_prefix(s->counts, s->cursor, n);
		uint64_t counted = SDL_GetTicksNS();
		o->counting      = counted - start;
		start            = counted;
		for (unsigned j = 0; j < s->count; ++j)
			members[s->cursor[key(s, j)]++] = (EarlyMember){j, j, 1};
	} else {
		for (unsigned j = 0; j < s->count; ++j)
			members[j] = (EarlyMember){j, j, 1};
	}
	o->scatter = SDL_GetTicksNS() - start;
}

void grouping_record(const SceneInput *s, vrx_encoder_t e, const vrx_buffer_slice_t *geometry, vrx_gring_slice_t matrices, Observation *o)
{
	EarlyMember *members = s->members;
	bool         grouped = s->method >= LINEAR;
	if (members)
		distribute(s, members, o);
	for (unsigned i = 0; i < s->count;) {
		unsigned j   = members ? members[i].first : i;
		Binding  b   = s->items[j].binding;
		unsigned end = i + 1;
#ifndef VRX_BENCH_SINGLETONS
		if (grouped)
			while (end < s->count && same(b, s->items[members[end].first].binding))
				end++;
#endif
		unsigned   first = grouped ? 0 : j, count = grouped ? s->count : 1;
		vrx_draw_t meta  = {.material = b.material, .sequence = grouped ? i : j};
		unsigned   flags = VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE;
		if (s->controls.recording) {
			vrx_version_id_t    sample = SAMPLE_BASE + b.material;
			vrx_graph_indexed_t g      = {
			     .id = 1, .bindings = {.slots.material = b.material, .sequence = meta.sequence, .samples = &sample, .sample_count = 1}, .mesh = {VERTEX_DATA, INDEX_DATA}, .instances = MATRICES, .vertex_range = {3 * b.mesh, 3}, .index_range = {3 * b.mesh, 3}, .instance_range = {first, count}, .flags = flags};
			REQUIRE(grouped ? early_record(e, &g, meta, NULL, members + i, end - i) : vrx_graph_draw_indexed(e, &g));
		} else {
			vrx_gcmd_indexed_t d = {
			.geometry       = {.vertices = {geometry[0].buffer, geometry[0].byte_offset + 60 * b.mesh, 60},
			      .indices               = {geometry[1].buffer, geometry[1].byte_offset + 6 * b.mesh, 6},
			      .vertex_stride         = 20,
			      .index_format          = VRX_INDEX_U16,
			      .count                 = 3},
			.instances      = {matrices.destination.buffer, matrices.destination.byte_offset + first * 64, count * 64},
			.instance_owner = matrices.instance_owner,
			.instance_count = count,
			.flags          = flags};
			REQUIRE(grouped ? early_record(e, NULL, meta, &d, members + i, end - i) : vrx_encoder_indexed(e, meta, &d));
		}
		i = end;
	}
}

#endif

/* Count the changing arrays and fixed packet arena, not allocator overhead
 * or process memory. Measure RSS and GPU allocations independently. */
void grouping_measure(const SceneInput *s, const vrx_frame_t *frame, const vrx_t2cmd_list_t *list, Observation *o)
{
	const vrx_workspace_t   *w = list->workspace;
	const vrx_recording_t   *r = frame->recording;
	const vrx_upload_plan_t *p = list->ring->uploads;
	o->packet_check            = list->stats.validate_ns;
	o->resolve                 = list->stats.resolve_ns;
	o->partition               = list->stats.partition_ns;
	o->sort                    = list->stats.sort_ns;
	o->gather                  = list->stats.gather_ns;
	o->batch_ns                = list->stats.batch_ns;
	o->requests                = list->stats.requested_copies;
	REQUIRE(list->stats.useful_bytes == list->stats.transferred_bytes);
	o->packets    = list->stats.input_draws;
	o->selections = p->selection_count;
#ifdef VRX_BENCH_ISOLATED
	o->scratch  = s->scratch;
	o->allocate = list->stats.allocate_ns;
	o->copy     = list->stats.copy_ns;
#else
	if (s->members)
		o->scratch = s->count * sizeof(EarlyMember) + keys(s) * 2 * sizeof(unsigned);
#endif
	o->retained = o->scratch + r->limits.workers * (r->limits.payload_bytes + r->limits.draws * sizeof(vrx_packet_t)) +
	              vrx_graph_capacity(r) + list->capacity + w->schedule.capacity * 2 * sizeof(vrx_entry_t) +
	              w->schedule.graph_capacity * (sizeof(vrx_pass_t) + sizeof(vrx_phase_desc_t)) +
	              r->phase_capacity * sizeof(*r->phases) + w->schedule.phase_capacity * sizeof(*w->schedule.offsets) +
	              w->capacity * sizeof(*w->phases) + w->phases->capacity * sizeof(*w->phases->batches) +
	              w->copies.capacity * sizeof(*w->copies.commands) + p->selection_capacity * sizeof(*p->selections) +
	              p->draw_capacity * sizeof(*p->draws) + p->operation_capacity * sizeof(*p->operations);
}

typedef struct {
	unsigned material, mesh, id;
} Expected;

static int compare(const void *l, const void *r)
{
	const Expected *a = l, *b = r;
	if (a->material != b->material)
		return a->material < b->material ? -1 : 1;
	if (a->mesh != b->mesh)
		return a->mesh < b->mesh ? -1 : 1;
	return (a->id > b->id) - (a->id < b->id);
}

/* Derive expectations from the unsorted projected inputs. The old asteroid
 * bins scatter matrices by mesh but the compiler visits them by texture. */
static void expected_order(const SceneInput *s, Expected *order, unsigned *location)
{
	for (unsigned j = 0; j < s->count; j++) {
		Binding b   = s->items[j].binding;
		order[j]    = (Expected){s->kind == PAINTER ? 0 : b.material, s->binned || s->method == MESH_ORDER ? b.mesh : 0, j};
		location[j] = j;
	}
	if (s->binned) {
		if (s->kind == ROCKS)
			for (unsigned j = 0; j < s->count; j++)
				order[j].material = 0;
		qsort(order, s->count, sizeof(*order), compare);
		for (unsigned j = 0; j < s->count; j++) {
			location[order[j].id] = j;
			order[j].material     = s->items[order[j].id].binding.material;
		}
	}
	qsort(order, s->count, sizeof(*order), compare);
}

void *grouping_audit(const SceneInput *s, const vrx_backend_t *backend, const vrx_t2cmd_list_t *list, const vrx_buffer_slice_t *geometry, Observation *o, unsigned *offset)
{
	unsigned  n = s->count, seen = 0, base = 0, material = UINT32_MAX, sampler = UINT32_MAX, draws = 0;
	Expected *order    = malloc(n * sizeof(*order));
	unsigned *location = malloc(n * sizeof(*location));
	void     *copy     = malloc(80 * n);
	REQUIRE(order && location && copy);
	expected_order(s, order, location);
	const vrx_upload_plan_t *plan = list->ring->uploads;
	REQUIRE(plan->used.owners == 1 && plan->selection_count == (logical(s) ? n : list->stats.input_draws));
	uint8_t                *upload      = NULL;
	vrx_t2cmd_bind_buffer_t bindings[2] = {0};
	uint64_t                storage[2]  = {0};
	for (size_t pos = 0; pos < list->head;) {
		const uint8_t *p = list->buffer + pos;
		uint32_t       op;
		memcpy(&op, p, sizeof op);
		size_t width = vrx_t2_op_size(op);
		REQUIRE(width && width <= list->head - pos);
		pos += width;
		switch (op) {
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t u;
			memcpy(&u, p, sizeof u);
			REQUIRE(!upload && u.destination.buffer.id == plan->buffers[VRX_FRAME_STORAGE].id &&
			        u.destination.byte_size == 80 * n && u.source_offset + 80 * n <= list->staging_size);
			upload  = list->ring->mapped_base + u.source_offset;
			*offset = u.destination.byte_offset;
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t table;
			memcpy(&table, p, sizeof table);
			REQUIRE(table.slot == (op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER));
			storage[table.slot] = table.buffer.id;
			break;
		}
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER:
			memcpy(bindings + (op == VRX_T2OP_BIND_INDEX_BUFFER), p, sizeof(*bindings));
			break;
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t h;
			memcpy(&h, p, sizeof h);
			material = h.handle;
			break;
		}
		case VRX_T2OP_BIND_SAMPLERS: {
			vrx_t2cmd_samplers_t h;
			memcpy(&h, p, sizeof h);
			sampler = h.material;
			break;
		}
		case VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET:
		case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET: {
			vrx_t2cmd_instance_index_offset_t b;
			memcpy(&b, p, sizeof b);
			REQUIRE(logical(s) == (op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET));
			base = b.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED: {
			vrx_t2cmd_draw_t draw;
			memcpy(&draw, p, sizeof draw);
			REQUIRE(upload && seen < n && draw.count == 3 && base == *offset / 16 + 4 * n + seen);
			Binding b = s->items[order[seen].id].binding;
			REQUIRE(b.material == material && sampler == material);
			for (unsigned a = 0; a < 2; ++a) {
				unsigned           bytes = a ? 6 : 60;
				vrx_buffer_slice_t slice = bindings[a].slice;
				REQUIRE(storage[a] == plan->buffers[VRX_FRAME_STORAGE].id && slice.buffer.id == geometry[a].buffer.id &&
				        slice.byte_offset == geometry[a].byte_offset + bytes * b.mesh && slice.byte_size == bytes);
			}
			unsigned run = 1;
			while (seen + run < n && (!s->cap || run < s->cap) && same(b, s->items[order[seen + run].id].binding))
				run++;
			REQUIRE(draw.instance_count == run);
			++draws;
			for (unsigned k = 0; k < run; k++, seen++) {
				vrx_instance_record_t rec;
				memcpy(&rec, upload + 64 * n + 16 * seen, sizeof rec);
				unsigned id = order[seen].id, address = 64 * location[id];
				REQUIRE(rec.byte_offset == *offset + address && rec.sequence == (logical(s) ? id : 0) && !rec.local_id && !rec.reserved);
				REQUIRE(!memcmp(upload + address, &s->items[id].model, 64));
				if (logical(s)) {
					vrx_selection_t sel = plan->selections[seen];
					REQUIRE(sel.logical && sel.owner == 1 && sel.count == 1 && sel.first == rec.byte_offset && sel.sequence == id);
				}
			}
			break;
		}
		}
	}
	REQUIRE(seen == n && draws == list->stats.emitted_draws);
	memcpy(copy, upload, 80 * n);
	vrx_validated_frame_t checked;
	REQUIRE(!vrx_validate_commands(backend, list, &checked));
	for (unsigned word = 0; word < 3; word++) {
		uint8_t *byte = upload + 64 * n + 4 * word;
		*byte ^= word ? 1 : 64;
		REQUIRE(vrx_validate_commands(backend, list, &checked));
		*byte ^= word ? 1 : 64;
		o->rejects++;
	}
	free(order);
	free(location);
	return copy;
}
