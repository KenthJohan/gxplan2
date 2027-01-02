/* Compile once per case. The two native recorders consume the same validated
 * frame. Only the original inputs supply expected addresses and shader IDs. */
#include "addressing.h"

enum { ELEMENTS  = 10,
	LAST         = ELEMENTS - 3,
	INSTANCES    = 2,
	PAYLOAD_SIZE = INDEX_DRAWS * INSTANCES * STRIDE,
	FETCH        = PAYLOAD_SIZE + 4 };
enum { PAYLOAD = 3,
	ARGUMENTS,
	OTHER_WIDTH,
	RESIDENT,
	COLOR };
typedef enum { MIXED,
	SLICES,
	SWITCHES } Sequence;
typedef struct {
	Sequence sequence;
	unsigned width, other;
	bool     logical;
} Case;

static const uint32_t ids[ELEMENTS] = {0, 1, 2, 1, 2, 0, 0, 2, 0, 1};

void index_upload(IndexTrace *trace, bool indices, const uint8_t *staging, uint64_t src, uint64_t dst, uint64_t size)
{
	CHECK(size && size <= ARENA && src <= ARENA - size && dst <= ARENA - size);
	memcpy((indices ? trace->indices : trace->storage) + dst, staging + src, size);
}

void index_direct(IndexTrace *trace, IndexBindings bindings, vrx_indexed_arguments_t args)
{
	CHECK(trace->count < INDEX_DRAWS);
	trace->draws[trace->count++] = (IndexDraw){.bindings = bindings, .args = args};
}

void index_indirect(IndexTrace *trace, IndexBindings bindings, uint64_t offset)
{
	CHECK(trace->count < INDEX_DRAWS && offset <= ARENA - sizeof(vrx_indexed_arguments_t));
	IndexDraw *draw = &trace->draws[trace->count++];
	*draw           = (IndexDraw){.bindings = bindings, .indirect = true, .fetch = offset};
	memcpy(&draw->args, trace->storage + offset, sizeof draw->args);
}

static void pack(uint8_t *dst, unsigned width)
{
	CHECK(dst);
	for (unsigned i = 0; i < ELEMENTS; ++i) {
		uint16_t narrow = ids[i];
		if (width == 2)
			memcpy(dst + i * width, &narrow, width);
		else
			memcpy(dst + i * width, ids + i, width);
	}
}

static uint8_t *record(vrx_encoder_t e, Device device, Case c)
{
	CHECK(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .color.output = COLOR}));
	CHECK(vrx_graph_root(e, VRX_ROOT_PRESENT, COLOR));
	CHECK(vrx_graph_vertices(e, VERTICES, &(vrx_vertex_range_t){device.vertices, 3, 20, 20, VRX_IMPORTED_INITIALIZED}));
	pack(vrx_graph_alloc(e, INDICES, &(vrx_allocation_t){VRX_ALLOC_INDEX, ELEMENTS, {0, c.width, c.width}}), c.width);
	if (c.sequence == SWITCHES) {
		pack(vrx_graph_alloc(e, OTHER_WIDTH, &(vrx_allocation_t){VRX_ALLOC_INDEX, ELEMENTS, {0, c.other, c.other}}), c.other);
		CHECK(vrx_graph_indices(e, RESIDENT, (vrx_buffer_slice_t){device.indices, 0, ELEMENTS * c.other}, c.other, VRX_IMPORTED_INITIALIZED));
	}
	uint8_t *payload = vrx_graph_alloc(e, PAYLOAD, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, INDEX_DRAWS * INSTANCES, {1, STRIDE, STRIDE}});
	CHECK(payload);
	for (unsigned i = 0; i < INDEX_DRAWS * INSTANCES; ++i)
		memset(payload + i * STRIDE, 10 + i, STRIDE);

	uint8_t *words = NULL;
	if (c.sequence == MIXED) {
		uint8_t *allocation = vrx_graph_alloc(e, ARGUMENTS, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 6, {0, 4, 4}});
		CHECK(allocation);
		memset(allocation, 0xff, 4);
		words = allocation + 4;
		memcpy(words, &(vrx_indexed_arguments_t){3, INSTANCES, 0, 0, 0}, sizeof(vrx_indexed_arguments_t));
	}
	/* Switch width on the same buffer, then switch buffers at fixed width.
	 * Reverse the payload selections so the record base cannot double as an ID. */
	static const unsigned versions[] = {INDICES, OTHER_WIDTH, RESIDENT};
	for (unsigned i = 0; i < INDEX_DRAWS; ++i) {
		bool                indirect = c.sequence == MIXED && i == 1;
		vrx_graph_indexed_t draw     = {
		    .id                = 1,
		    .bindings.sequence = 41 + i,
		    .flags             = c.logical ? VRX_GCMD_INDEXED_LOGICAL_IDS : 0,
		    .mesh              = {VERTICES, c.sequence == SWITCHES ? versions[i] : INDICES},
		    .index_range       = {c.sequence == SLICES && i < 2 ? i * 3 : LAST, 3},
		    .instances         = PAYLOAD,
		    .instance_range    = {(INDEX_DRAWS - 1 - i) * INSTANCES, INSTANCES},
		    .arguments         = indirect ? ARGUMENTS : 0,
		    .argument_offset   = indirect ? 4 : 0,
        };
		CHECK(vrx_graph_draw_indexed(e, &draw));
	}
	return words;
}

/* Exercise submission on the live mapping. Corrupt only copies of the T2
 * operands. Each mutation must fail before publication, then pass on restore. */
static unsigned check_t2(vrx_backend_t *b, const vrx_t2cmd_list_t *list, uint8_t *words, Case c)
{
	uint8_t bytes[ARENA];
	CHECK(list->head <= sizeof bytes);
	memcpy(bytes, list->buffer, list->head);
	vrx_t2cmd_list_t modified = *list;
	modified.buffer           = bytes;
	modified.capacity         = sizeof bytes;
	unsigned draws = 0, binds = 0;
	for (size_t at = 0; at < list->head;) {
		uint32_t op;
		size_t   size = command_size(list, at, &op);
		if (op == VRX_T2OP_BIND_INDEX_BUFFER) {
			++binds;
			if (words) {
				vrx_t2cmd_bind_buffer_t cmd;
				memcpy(&cmd, bytes + at, sizeof cmd);
				CHECK(!draws && cmd.element_size == c.width && cmd.slice.byte_offset == LAST * c.width && cmd.slice.byte_size == 3 * c.width);
				uint8_t *offset = bytes + at + offsetof(vrx_t2cmd_bind_buffer_t, slice.byte_offset);
				reject_word(b, &modified, offset, 1);         /* Misaligned. */
				reject_word(b, &modified, offset, c.width);   /* Aligned but wrong slice. */
				reject_word(b, &modified, offset, ARENA * 4); /* Beyond the allocation. */
				reject_word(b, &modified, bytes + at + offsetof(vrx_t2cmd_bind_buffer_t, element_size), 1);
			}
		} else if (op == VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET || op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET) {
			CHECK((op == VRX_T2OP_PUSH_LOGICAL_ID_OFFSET) == c.logical);
			reject_word(b, &modified, bytes + at + offsetof(vrx_t2cmd_instance_index_offset_t, index), 1);
		} else if (op == VRX_T2OP_DRAW_INDEXED || op == VRX_T2OP_DRAW_INDEXED_INDIRECT) {
			bool indirect = words && draws == 1;
			CHECK((op == VRX_T2OP_DRAW_INDEXED_INDIRECT) == indirect);
			if (indirect) {
				reject_word(b, &modified, bytes + at + offsetof(vrx_t2cmd_indirect_t, offset), 4);
				for (size_t i = 0; i < sizeof(vrx_indexed_arguments_t); i += 4)
					reject_word(b, list, words + i, 1);
			} else
				reject_word(b, &modified, bytes + at + offsetof(vrx_t2cmd_draw_t, count), 4);
			++draws;
		}
		at += size;
	}
	CHECK(draws == INDEX_DRAWS && list->stats.emitted_draws == draws);
	return binds;
}

static void check_draws(const IndexTrace *trace, Case c, bool trial)
{
	CHECK(trace->count == INDEX_DRAWS);
	uint8_t resident[ELEMENTS * 4];
	pack(resident, c.other);
	for (unsigned i = 0; i < INDEX_DRAWS; ++i) {
		const IndexDraw        *d        = trace->draws + i;
		IndexBindings           b        = d->bindings;
		vrx_indexed_arguments_t a        = d->args;
		bool                    indirect = c.sequence == MIXED && i == 1;
		bool                    second   = c.sequence == SWITCHES && i == 1;
		unsigned                w        = c.sequence == SWITCHES && i ? c.other : c.width;
		unsigned                start    = second ? ELEMENTS * c.width : 0;
		unsigned                first    = c.sequence == SLICES ? (unsigned[]){0, 3, LAST}[i] : LAST;
		unsigned                expected = start + first * w;
		CHECK(d->indirect == indirect && (!indirect || d->fetch == FETCH));
		CHECK(b.resident == (c.sequence == SWITCHES && i == 2) && b.width == w && b.vertex_offset == 20);
		CHECK(a.index_count == 3 && a.instance_count == INSTANCES && !a.vertex_offset && !a.first_instance);
		uint64_t begin = b.index_offset + (uint64_t)a.first_index * w;
		uint64_t end   = begin + (uint64_t)a.index_count * w;
		CHECK(begin == expected && end == expected + 3 * w && end <= start + ELEMENTS * w);
		if (trial && !indirect)
			CHECK(!b.index_offset && a.first_index == expected / w);
		else
			CHECK(b.index_offset == expected && !a.first_index);
		const uint8_t *indices = b.resident ? resident : trace->indices;
		for (unsigned j = 0; j < a.index_count; ++j) {
			uint32_t id;
			if (w == 2) {
				uint16_t narrow;
				memcpy(&narrow, indices + begin + j * w, w);
				id = narrow;
			} else
				memcpy(&id, indices + begin + j * w, w);
			CHECK(id < 3 && id == ids[first + j]);
		}
		for (unsigned j = 0; j < a.instance_count; ++j) {
			vrx_instance_record_t rec;
			uint64_t              at = ((uint64_t)b.base + a.first_instance + j) * sizeof rec;
			CHECK(at <= ARENA - sizeof rec);
			memcpy(&rec, trace->storage + at, sizeof rec);
			unsigned slot = (unsigned[]){4, 2, 0}[i] + j;
			CHECK(rec.sequence == (c.logical ? 41 + i : 0) && rec.local_id == (c.logical ? j : 0) && !rec.reserved);
			CHECK(rec.byte_offset == slot * STRIDE && trace->storage[rec.byte_offset] == 10 + slot);
		}
	}
}

static void compare(Case c, vrx_compile_mode_t mode)
{
	static const char *names[] = {"mixed-index", "index-slices", "index-switches"};
	describe(names[c.sequence], GRAPH, CONTIGUOUS, mode);
	vrx_backend_t b;
	test_backend_init(&b, ARENA);
	b.state->caps.max_indirect_draws = 1;

	Device device = {
	.vertices = test_buffer(&b, VRX_BUFFER_VERTEX, 80),
	.indices  = test_buffer(&b, VRX_BUFFER_INDEX, ELEMENTS * c.other),
	};
	vrx_frame_t frame;
	CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, INDEX_DRAWS, ARENA}));
	CHECK(vrx_backend_begin(&b));
	CHECK(vrx_frame_begin_graph(&frame, b.resources, &b.ring, (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR}));
	uint8_t         *words = record(vrx_frame_encoder(&frame, 0), device, c);
	vrx_t2cmd_list_t list  = {0};
	CHECK(vrx_frame_compile(&frame, &list, mode, NULL));
	unsigned binds = check_t2(&b, &list, words, c);
	uint8_t  commands[ARENA], staging[ARENA];
	CHECK(list.staging_size <= ARENA);
	memcpy(commands, list.buffer, list.head);
	memcpy(staging, b.ring.mapped_base, list.staging_size);
	IndexTrace traces[2] = {0};
	for (unsigned trial = 0; trial < 2; ++trial) {
		vrx_validated_frame_t checked;
		CHECK(!vrx_validate_commands(&b, &list, &checked) && checked.list == &list);
		memset(traces[trial].indices, 0xff, ARENA);
		memset(traces[trial].storage, 0xff, ARENA);
		capture_indices(&b, &checked, device, trial, traces + trial);
		CHECK(!memcmp(commands, list.buffer, list.head) && !memcmp(staging, b.ring.mapped_base, list.staging_size));
		check_draws(traces + trial, c, trial);
	}
	CHECK(binds == (c.sequence == MIXED ? 1 : 3));
	CHECK(traces[0].binds == binds && traces[1].binds == (c.sequence == SLICES ? 1 : 3));
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&frame);
	CHECK(vrx_backend_cancel(&b) && vrx_backend_fini(&b));
}

void test_index_addressing(void)
{
	for (int mode = VRX_COMPILE_OPTIMIZED; mode <= VRX_COMPILE_REFERENCE; ++mode)
		for (Sequence sequence = MIXED; sequence <= SWITCHES; ++sequence)
			for (unsigned logical = 0; logical <= 1; ++logical) {
				compare((Case){sequence, VRX_INDEX_U16, VRX_INDEX_U32, logical}, mode);
				compare((Case){sequence, VRX_INDEX_U32, VRX_INDEX_U16, logical}, mode);
			}
}
