/* This translation unit has no fixture declarations or compiler internals.
 * Replay just the bounded device ABI. An unrecognized command is a failure. */
#include "observations.h"

typedef struct {
	uint8_t bytes[ARENA];
	bool    uploaded[ARENA];
	int     writer[RESERVATIONS * REF_CELLS];
} Storage;

typedef struct {
	unsigned                pipeline, material, base;
	vrx_t2cmd_bind_buffer_t vertices, indices;
	bool                    payload, table, pushed;
} Bindings;

size_t command_size(const vrx_t2cmd_list_t *list, size_t at, uint32_t *op)
{
	CHECK(at <= list->head && sizeof(*op) <= list->head - at);
	memcpy(op, list->buffer + at, sizeof(*op));
	size_t n = vrx_t2_op_size(*op);
	CHECK(n && n <= list->head - at);
	return n;
}

void cut(Expansion *a)
{
	CHECK(a->records < REF_TOTAL);
	if (a->records)
		a->cuts |= 1u << (a->records - 1);
}

static void upload(Counts *counts, Storage *memory, const vrx_t2cmd_list_t *list, Device device, vrx_t2cmd_upload_buffer_t cmd)
{
	unsigned dst = cmd.destination.byte_offset, n = cmd.destination.byte_size;
	CHECK(cmd.source_generation == list->generation && list->generation == list->ring->generation);
	CHECK(cmd.destination.buffer.id == device.storage.id && n && !((dst | n | cmd.source_offset) & 3));
	CHECK(dst < ARENA && n <= ARENA - dst && cmd.source_offset <= list->staging_size && n <= list->staging_size - cmd.source_offset);
	/* Fixed producer binding in slot zero. Table bases are independent
	 * of staging addresses and may lie inside a coalesced transfer. */
	if (dst < PAYLOAD_BYTES)
		CHECK(cmd.source_offset == dst);
	++counts->uploads;
	for (unsigned i = dst; i < dst + n; ++i) {
		CHECK(!memory->uploaded[i]);
		memory->uploaded[i] = true;
		if (i < PAYLOAD_BYTES)
			++counts->entry_bytes;
		else
			++counts->table_bytes;
	}
	memcpy(memory->bytes + dst, list->ring->mapped_base + cmd.source_offset, n);
}

static RefCell payload(const Storage *memory, unsigned offset)
{
	CHECK(offset < PAYLOAD_BYTES && offset % STRIDE == 0);
	unsigned word;
	memcpy(&word, memory->bytes + offset, sizeof(word));
	for (unsigned i = 0; i < STRIDE; ++i) {
		CHECK(memory->uploaded[offset + i]);
		CHECK(memory->bytes[offset + i] == ((unsigned char *)&word)[i % sizeof(word)]);
	}
	int slot   = offset / STRIDE;
	int writer = memory->writer[slot];
	return (RefCell){writer ? PATCH : FIRST + slot / REF_CELLS, slot % REF_CELLS, writer, word};
}

static void read_cell(RefExecution *run, int r, RefCell cell)
{
	RefRecord *record           = &run->step.record[r];
	int        k                = record->nreads++;
	record->read[k]             = (RefSelection){cell.version, 1u << cell.index};
	run->read[r][k][cell.index] = cell;
}

/* The only transfer into the first reservation is the patch. Its
 * destination cell and source are decoded from the actual byte ranges. */
static void transfer(Expansion *a, Storage *memory, Device device, vrx_t2cmd_copy_buffer_t cmd)
{
	unsigned dst = cmd.destination.byte_offset;
	CHECK(cmd.source.id == device.storage.id && cmd.destination.buffer.id == device.storage.id);
	CHECK(cmd.destination.byte_size == STRIDE && dst < PAYLOAD_BYTES / 2 && dst % STRIDE == 0);
	CHECK(cmd.source_offset >= PAYLOAD_BYTES / 2);
	RefCell src = payload(memory, cmd.source_offset);
	cut(a);
	++a->counts.copies;
	a->counts.copy_bytes += cmd.destination.byte_size;
	CHECK(a->trace.nsteps < REF_OPS);
	RefExecution *run = &a->trace.run[a->trace.nsteps++];
	int           c   = dst / STRIDE;
	run->step         = (RefStep){.name = PATCH_OP, .function = REF_ADD, .nrecords = 1, .nwrites = 1, .write = {{PATCH, 1u << c, 1u << c}}};
	read_cell(run, 0, src);
	memcpy(memory->bytes + dst, memory->bytes + cmd.source_offset, STRIDE);
	memory->writer[c] = PATCH_OP;
	run->result[0][c] = payload(memory, dst).value;
	++a->records;
}

static void draw(Expansion *a, const Storage *memory, Device device, Bindings *b,
unsigned group, vrx_t2cmd_draw_t cmd)
{
	vrx_buffer_slice_t v = b->vertices.slice, i = b->indices.slice;
	CHECK(v.buffer.id == device.vertices.id && b->vertices.element_size == 20);
	CHECK(v.byte_size == TRIANGLE && !(v.byte_offset % TRIANGLE) && v.byte_offset / TRIANGLE < MESHES);
	CHECK(i.buffer.id == device.indices.id && b->indices.element_size == VRX_INDEX_U16);
	CHECK(!i.byte_offset && i.byte_size == 6);
	CHECK(b->payload && b->table && b->pushed && b->pipeline != UINT32_MAX && b->material != UINT32_MAX);
	CHECK(cmd.instance_count && cmd.instance_count <= REF_TOTAL - a->records);
	cut(a);
	++a->counts.draws;
	a->counts.instances += cmd.instance_count;
	for (unsigned j = 0; j < cmd.instance_count; ++j) {
		vrx_instance_record_t rec;
		size_t                at = ((uint64_t)b->base + j) * sizeof(rec);
		CHECK(at >= PAYLOAD_BYTES && at <= ARENA - sizeof(rec));
		for (size_t byte = at; byte < at + sizeof(rec); ++byte)
			CHECK(memory->uploaded[byte]);
		memcpy(&rec, memory->bytes + at, sizeof(rec));
		CHECK(!rec.reserved);
		RefCell       source   = payload(memory, rec.byte_offset);
		int           owner    = 1 + rec.byte_offset / (STRIDE * REF_CELLS);
		int           mesh     = v.byte_offset / TRIANGLE;
		RefTrace     *t        = &a->trace;
		RefExecution *run      = t->nsteps ? &t->run[t->nsteps - 1] : NULL;
		unsigned      params[] = {b->pipeline, b->material, cmd.count, group};
		/* Only join fragments with the same identity and effective state.
		 * A reused base across a group marker starts a distinct occurrence. */
		if (!run || run->step.function != REF_MAXIMUM || (unsigned)run->step.name != rec.sequence ||
		    memcmp(run->step.parameter, params, sizeof(params))) {
			CHECK(t->nsteps < REF_OPS);
			run                = &t->run[t->nsteps++];
			run->step.name     = rec.sequence;
			run->step.function = REF_MAXIMUM;
			memcpy(run->step.parameter, params, sizeof(params));
		}
		int r = run->step.nrecords++;
		CHECK(r < REF_RECORDS);
		run->step.record[r] = (RefRecord){.ordinal = r, .label = owner, .local = rec.local_id, .constant = rec.byte_offset};
		read_cell(run, r, (RefCell){VERTICES, mesh, 0, 1u + mesh});
		read_cell(run, r, (RefCell){INDICES, 0, 0, 3});
		read_cell(run, r, source);
		++a->records;
	}
	b->pushed = false;
}

/* Commit once after joining consecutive fragments. The test shader
 * observes the maximum token and pipeline 3 has an additional effect. */
static void events(RefTrace *t)
{
	for (int i = 0; i < t->nsteps; ++i) {
		const RefExecution *run = &t->run[i];
		const RefStep      *s   = &run->step;
		if (s->function != REF_MAXIMUM)
			continue;
		unsigned maximum = 0;
		for (int r = 0; r < s->nrecords; ++r)
			for (int k = 0; k < s->record[r].nreads; ++k)
				for (int c = 0; c < REF_CELLS; ++c)
					if (run->read[r][k][c].value > maximum)
						maximum = run->read[r][k][c].value;
		t->event[t->nevents++] = (RefEvent){s->name, 0, {DRAW_EVENT, true}, maximum};
		if (s->parameter[0] == EFFECT_PIPELINE)
			t->event[t->nevents++] = (RefEvent){s->name, 1, {EFFECT_EVENT, true}, maximum};
	}
}

void decode(const vrx_t2cmd_list_t *list, Device device, Expansion *a)
{
	*a              = (Expansion){0};
	Storage  memory = {0};
	Bindings b      = {0};
	Counts  *counts = &a->counts;
	bool     render = false, copy = false, drew = false;
	unsigned group = 0;
	CHECK(list->staging_size <= ARENA && list->ring->frame_index == 0);
	for (size_t at = 0; at < list->head;) {
		uint32_t       op;
		const uint8_t *data = list->buffer + at;
		size_t         n    = command_size(list, at, &op);
		at += n;
		counts->command_bytes += n;
		if (op == VRX_T2OP_BEGIN_COPY_PASS) {
			CHECK(!copy && !render);
			++counts->copy_passes;
			copy = true;
		} else if (op == VRX_T2OP_END_COPY_PASS) {
			CHECK(copy);
			copy = false;
		} else if (op == VRX_T2OP_UPLOAD_BUFFER) {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			CHECK(copy && !a->records);
			upload(counts, &memory, list, device, cmd);
		} else if (op == VRX_T2OP_COPY_BUFFER) {
			vrx_t2cmd_copy_buffer_t cmd;
			memcpy(&cmd, data, sizeof(cmd));
			CHECK(copy);
			transfer(a, &memory, device, cmd);
		} else if (op == VRX_T2OP_BEGIN_RENDER_PASS || op == VRX_T2OP_BEGIN_GRAPH_PASS) {
			vrx_t2cmd_graph_pass_t cmd = {0};
			memcpy(&cmd, data, vrx_t2_op_size(op));
			CHECK(!render && !copy && !cmd.pass.target && cmd.pass.color.store == VRX_STORE);
			CHECK((op == VRX_T2OP_BEGIN_GRAPH_PASS) == !!cmd.work && cmd.work <= UINT32_MAX / 2);
			if (cmd.pass.color.load == VRX_CLEAR)
				CHECK(!memcmp(cmd.pass.color.clear, (float[4]){0}, sizeof(cmd.pass.color.clear)));
			else
				CHECK(cmd.pass.color.load == VRX_LOAD && group && cmd.work);
			CHECK(cmd.work || !a->records);
			++counts->passes;
			counts->groups += cmd.work != 0;
			counts->loads += cmd.pass.color.load == VRX_LOAD;
			counts->stores += cmd.pass.color.store == VRX_STORE;
			group  = 2 * cmd.work + (cmd.pass.color.load == VRX_LOAD);
			render = true;
			drew   = false;
			b      = (Bindings){.pipeline = UINT32_MAX};
		} else {
			CHECK(render);
			switch (op) {
			case VRX_T2OP_END_RENDER_PASS:
				CHECK(drew);
				render = false;
				break;
			case VRX_T2OP_NEXT_GRAPH_GROUP: {
				vrx_t2cmd_graph_group_t cmd;
				memcpy(&cmd, data, sizeof(cmd));
				CHECK(group && cmd.work && cmd.work <= UINT32_MAX / 2 && drew);
				/* A continuation preserves the preceding color. */
				++counts->groups;
				group = 2 * cmd.work + 1;
				drew  = false;
				break;
			}
			case VRX_T2OP_BIND_PIPELINE:
			case VRX_T2OP_BIND_MATERIAL: {
				vrx_t2cmd_bind_handle_t cmd;
				memcpy(&cmd, data, sizeof(cmd));
				if (op == VRX_T2OP_BIND_PIPELINE) {
					++counts->pipeline_binds;
					b = (Bindings){.pipeline = cmd.handle, .material = UINT32_MAX};
				} else {
					++counts->material_binds;
					b.material = cmd.handle;
				}
				break;
			}
			case VRX_T2OP_BIND_VERTEX_BUFFER:
				++counts->vertex_binds;
				memcpy(&b.vertices, data, sizeof(b.vertices));
				break;
			case VRX_T2OP_BIND_INDEX_BUFFER:
				++counts->index_binds;
				memcpy(&b.indices, data, sizeof(b.indices));
				break;
			case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
			case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
				vrx_t2cmd_bind_storage_t cmd;
				memcpy(&cmd, data, sizeof(cmd));
				CHECK(cmd.slot == (op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER) && cmd.buffer.id == device.storage.id);
				if (cmd.slot) {
					++counts->table_binds;
					b.table = true;
				} else {
					++counts->payload_binds;
					b.payload = true;
				}
				break;
			}
			case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET: {
				++counts->pushes;
				vrx_t2cmd_instance_index_offset_t cmd;
				memcpy(&cmd, data, sizeof(cmd));
				b.base   = cmd.index;
				b.pushed = true;
				break;
			}
			case VRX_T2OP_DRAW_INDEXED: {
				vrx_t2cmd_draw_t cmd;
				memcpy(&cmd, data, sizeof(cmd));
				draw(a, &memory, device, &b, group, cmd);
				drew = true;
				break;
			}
			default:
				CHECK(false);
			}
		}
	}
	CHECK(!render && !copy);
	events(&a->trace);
	/* The external exit request and the installed source tags are
	 * independent. Untouched cells can have an older source. */
	RefExit *out = &a->trace.output[a->trace.noutputs++];
	out->request = (RefOutput){1, {device.exit_version, (1u << REF_CELLS) - 1}};
	for (unsigned c = 0; c < REF_CELLS; ++c)
		out->cell[c] = payload(&memory, c * STRIDE);
}
