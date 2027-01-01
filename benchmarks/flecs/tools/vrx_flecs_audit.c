/* Only the measurement target decodes private opcodes. Verify actual T2
 * bindings and replay storage uploads before the mapping is released. */
#include "../src/Vrx.h"
#include "../../../vendor/vrx/src/rendering/vrx_t2.h"
#include <string.h>

typedef struct {
	unsigned phase, key, slot, view;
} Expected;

static int compare(const void *lhs, const void *rhs)
{
	const Expected *a = lhs, *b = rhs;
	if (a->phase != b->phase)
		return (int)a->phase - (int)b->phase;
	if (a->key != b->key)
		return (int)a->key - (int)b->key;
	return (int)a->slot - (int)b->slot;
}

void audit_frame(const Frame *f)
{
	const World            *w       = f->world;
	const vrx_t2cmd_list_t *list    = &f->list;
	unsigned                n       = f->count;
	Expected               *order   = malloc(w->views * w->count * sizeof *order);
	uint8_t                *storage = malloc(n * 80);
	REQUIRE(order && storage);
	unsigned count = 0;
	for (unsigned view = 0; view < w->views; view++) {
		for (unsigned id = 0; id < w->count; id++) {
			if ((f->reference || w->config.visibility != ALL) && !in_camera(w, id, view))
				continue;
			Instance i     = expected_instance(w, id, view);
			unsigned key   = w->config.scene == UI ? 0 : i.phase == 3 ? 7 - i.depth :
			                                                            i.binding.material;
			order[count++] = (Expected){i.phase, key, id, view};
		}
	}
	REQUIRE(count == n);
	qsort(order, n, sizeof *order, compare);
	unsigned copies = 0, bytes = 0, start = 0, seen = 0;
	uint64_t storage_id = 0;
	unsigned pipeline = UINT32_MAX, material = UINT32_MAX, sampler = UINT32_MAX;
	unsigned vertex = UINT32_MAX, index = UINT32_MAX, base = UINT32_MAX, slots = 0;
	for (size_t cursor = 0; cursor < list->head;) {
		const uint8_t *data = list->buffer + cursor;
		uint32_t       op;
		REQUIRE(list->head - cursor >= sizeof op);
		memcpy(&op, data, sizeof op);
		size_t width = vrx_t2_op_size(op);
		REQUIRE(width && width <= list->head - cursor);
		cursor += width;
		switch (op) {
		case VRX_T2OP_UPLOAD_BUFFER: {
			vrx_t2cmd_upload_buffer_t u;
			memcpy(&u, data, sizeof u);
			if (++copies <= 2)
				break;
			vrx_buffer_slice_t dst = u.destination;
			if (copies == 3) {
				start      = dst.byte_offset;
				storage_id = dst.buffer.id;
			}
			REQUIRE(dst.buffer.id == storage_id && dst.byte_offset == start + bytes && dst.byte_size <= 80 * n - bytes);
			REQUIRE(u.source_offset + dst.byte_size <= list->staging_size);
			memcpy(storage + bytes, list->ring->mapped_base + u.source_offset, dst.byte_size);
			bytes += dst.byte_size;
			break;
		}
		case VRX_T2OP_BIND_PIPELINE:
		case VRX_T2OP_BIND_MATERIAL: {
			vrx_t2cmd_bind_handle_t h;
			memcpy(&h, data, sizeof h);
			if (op == VRX_T2OP_BIND_PIPELINE)
				pipeline = h.handle;
			else
				material = h.handle;
			break;
		}
		case VRX_T2OP_BIND_SAMPLERS: {
			vrx_t2cmd_samplers_t s;
			memcpy(&s, data, sizeof s);
			REQUIRE(!s.first && s.count == 1);
			sampler = s.material;
			break;
		}
		case VRX_T2OP_BIND_VERTEX_STORAGE_BUFFER:
		case VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER: {
			vrx_t2cmd_bind_storage_t b;
			memcpy(&b, data, sizeof b);
			REQUIRE(b.buffer.id == storage_id && b.slot == (op == VRX_T2OP_BIND_INSTANCE_INDEX_BUFFER));
			slots |= 1u << b.slot;
			break;
		}
		case VRX_T2OP_BIND_VERTEX_BUFFER:
		case VRX_T2OP_BIND_INDEX_BUFFER: {
			vrx_t2cmd_bind_buffer_t b;
			memcpy(&b, data, sizeof b);
			bool               v     = op == VRX_T2OP_BIND_VERTEX_BUFFER;
			vrx_buffer_slice_t whole = v ? f->vertices.destination : f->indices.destination;
			REQUIRE(b.slice.buffer.id == whole.buffer.id && b.slice.byte_size == (v ? 60u : 6u));
			REQUIRE(b.element_size == (v ? 20u : VRX_INDEX_U16));
			if (v)
				vertex = b.slice.byte_offset - whole.byte_offset;
			else
				index = b.slice.byte_offset - whole.byte_offset;
			break;
		}
		case VRX_T2OP_PUSH_LOGICAL_ID_OFFSET: {
			vrx_t2cmd_instance_index_offset_t b;
			memcpy(&b, data, sizeof b);
			base = b.index;
			break;
		}
		case VRX_T2OP_DRAW_INDEXED: {
			vrx_t2cmd_draw_t d;
			memcpy(&d, data, sizeof d);
			REQUIRE(d.count == 3 && d.instance_count && d.instance_count <= n - seen && slots == 3 && bytes == 80 * n);
			REQUIRE(base == start / 16 + 4 * n + seen && pipeline == 0);
			unsigned phase = order[seen].phase;
			for (unsigned j = 0; j < d.instance_count; j++, seen++) {
				Expected              e   = order[seen];
				Instance              obj = expected_instance(w, e.slot, e.view);
				vrx_instance_record_t rec;
				memcpy(&rec, storage + 64 * n + 16 * seen, sizeof rec);
				REQUIRE(phase == e.phase && material == obj.binding.material && sampler == material);
				REQUIRE(vertex == 60 * obj.binding.mesh && index == 6 * obj.binding.mesh);
				REQUIRE(rec.sequence <= e.slot && rec.local_id == e.slot - rec.sequence && !rec.reserved);
				REQUIRE(rec.byte_offset >= start && rec.byte_offset - start < n * 64 && !(rec.byte_offset % 64));
				REQUIRE(!memcmp(storage + (rec.byte_offset - start), &obj.model, sizeof obj.model));
			}
			break;
		}
		case VRX_T2OP_BEGIN_COPY_PASS:
		case VRX_T2OP_END_COPY_PASS:
		case VRX_T2OP_BEGIN_RENDER_PASS:
		case VRX_T2OP_END_RENDER_PASS:
			break;
		default:
			REQUIRE(false);
		}
	}
	REQUIRE(seen == n && copies == list->stats.emitted_copies);
	free(storage);
	free(order);
}
