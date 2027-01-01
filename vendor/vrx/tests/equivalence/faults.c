/* Mutate bytes on the producer side of the observer. The original trace is
 * used only to prove what stayed equal, never to decode the new stream. */
#include "observations.h"
#include "../../src/rendering/backend/internal.h"

static size_t find(const vrx_t2cmd_list_t *list, unsigned wanted, unsigned skip)
{
	for (size_t at = 0; at < list->head;) {
		uint32_t op;
		size_t   n = command_size(list, at, &op);
		if (op == wanted && !skip--)
			return at;
		at += n;
	}
	CHECK(false);
	return 0;
}

/* Locate a table word through its actual upload, including a table in
 * the middle of a coalesced transfer. */
static uint8_t *record(const vrx_t2cmd_list_t *list, unsigned index)
{
	unsigned batch = 0;
	for (;;) {
		size_t           draw = find(list, VRX_T2OP_DRAW_INDEXED, batch);
		vrx_t2cmd_draw_t cmd;
		memcpy(&cmd, list->buffer + draw, sizeof(cmd));
		if (index < cmd.instance_count)
			break;
		index -= cmd.instance_count;
		++batch;
	}
	size_t                            push = find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, batch);
	vrx_t2cmd_instance_index_offset_t base;
	memcpy(&base, list->buffer + push, sizeof(base));
	unsigned at = (base.index + index) * sizeof(vrx_instance_record_t);
	for (size_t p = 0; p < push;) {
		uint32_t op;
		size_t   n = command_size(list, p, &op);
		if (op == VRX_T2OP_UPLOAD_BUFFER) {
			vrx_t2cmd_upload_buffer_t cmd;
			memcpy(&cmd, list->buffer + p, sizeof(cmd));
			unsigned rel = at - cmd.destination.byte_offset;
			if (rel < cmd.destination.byte_size) {
				CHECK(sizeof(vrx_instance_record_t) <= cmd.destination.byte_size - rel);
				return list->ring->mapped_base + cmd.source_offset + rel;
			}
		}
		p += n;
	}
	CHECK(false);
	return NULL;
}

/* Mutate the live mapping. A cloned ring would fail the generation
 * check before reaching the record under test. Never replay a fault. */
static void reject_word(vrx_backend_t *backend, const vrx_t2cmd_list_t *list, uint8_t *word, uint32_t mask)
{
	vrx_validated_frame_t checked = {0};
	uint32_t              saved;
	memcpy(&saved, word, sizeof(saved));
	uint32_t changed = saved ^ mask;
	memcpy(word, &changed, sizeof(changed));
	CHECK(vrx_validate_commands(backend, list, &checked) && !checked.list);
	memcpy(word, &saved, sizeof(saved));
	CHECK(!vrx_validate_commands(backend, list, &checked) && checked.list == list);
}

void check_submission(vrx_backend_t *backend, const vrx_t2cmd_list_t *list, const Counts *counts)
{
	vrx_validated_frame_t checked;
	CHECK(!vrx_validate_commands(backend, list, &checked));
	for (unsigned i = 0; i < counts->instances; ++i) {
		uint8_t *p = record(list, i);
		/* Valid but unselected addresses within the same owner and
		 * across adjacent owners, then misalignment and all ID words. */
		reject_word(backend, list, p, STRIDE);
		reject_word(backend, list, p, REF_CELLS * STRIDE);
		for (unsigned j = 0; j < 4; ++j)
			reject_word(backend, list, p + j * sizeof(uint32_t), 1);
	}
	uint8_t bytes[ARENA];
	CHECK(list->head <= sizeof(bytes));
	memcpy(bytes, list->buffer, list->head);
	vrx_t2cmd_list_t modified = *list;
	modified.buffer           = bytes;
	modified.capacity         = sizeof(bytes);
	for (unsigned i = 0; i < counts->draws; ++i) {
		uint8_t *push = bytes + find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, i);
		reject_word(backend, &modified, push + offsetof(vrx_t2cmd_instance_index_offset_t, index), 1);
		reject_word(backend, &modified, push, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET ^ VRX_T2OP_PUSH_INSTANCE_INDEX_OFFSET);
	}
}

static void insert(vrx_t2cmd_list_t *list, uint8_t *bytes, size_t at, size_t extra)
{
	CHECK(at <= list->head && list->head + extra <= ARENA);
	memmove(bytes + at + extra, bytes + at, list->head - at);
	list->head += extra;
}

static void split_draw(vrx_t2cmd_list_t *list, uint8_t *bytes)
{
	vrx_t2cmd_instance_index_offset_t push;
	vrx_t2cmd_draw_t                  draw;
	size_t                            at = find(list, VRX_T2OP_DRAW_INDEXED, 0);
	memcpy(&draw, bytes + at, sizeof(draw));
	memcpy(&push, bytes + find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, 0), sizeof(push));
	CHECK(draw.instance_count == 2);
	draw.instance_count = 1;
	memcpy(bytes + at, &draw, sizeof(draw));
	at += sizeof(draw);
	++push.index;
	insert(list, bytes, at, sizeof(push) + sizeof(draw));
	memcpy(bytes + at, &push, sizeof(push));
	memcpy(bytes + at + sizeof(push), &draw, sizeof(draw));
}

/* Undo coalescing at the first whole producer reservation. */
static void split_upload(vrx_t2cmd_list_t *list, uint8_t *bytes)
{
	size_t                    at = find(list, VRX_T2OP_UPLOAD_BUFFER, 0);
	vrx_t2cmd_upload_buffer_t cmd;
	memcpy(&cmd, bytes + at, sizeof(cmd));
	unsigned n = REF_CELLS * STRIDE;
	CHECK(!cmd.destination.byte_offset && cmd.destination.byte_size > n);
	vrx_t2cmd_upload_buffer_t prefix = cmd;
	prefix.destination.byte_size     = n;
	cmd.source_offset += n;
	cmd.destination.byte_offset += n;
	cmd.destination.byte_size -= n;
	insert(list, bytes, at, sizeof(cmd));
	memcpy(bytes + at, &prefix, sizeof(prefix));
	memcpy(bytes + at + sizeof(prefix), &cmd, sizeof(cmd));
}

/* The first three equal inputs fit as 1+2 or 2+1. Retain the same
 * records and effective state when moving the cut or removing it. */
static void change_cut(vrx_t2cmd_list_t *list, uint8_t *bytes, bool recut)
{
	size_t           first  = find(list, VRX_T2OP_DRAW_INDEXED, 0);
	size_t           second = find(list, VRX_T2OP_DRAW_INDEXED, 1);
	vrx_t2cmd_draw_t draw, next;
	memcpy(&draw, bytes + first, sizeof(draw));
	memcpy(&next, bytes + second, sizeof(next));
	if (recut) {
		CHECK(draw.instance_count + next.instance_count == 3 && draw.instance_count != next.instance_count);
		vrx_t2cmd_instance_index_offset_t base;
		memcpy(&base, bytes + find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, 0), sizeof(base));
		base.index += next.instance_count;
		memcpy(bytes + find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, 1), &base, sizeof(base));
		memcpy(bytes + first, &next, sizeof(next));
		memcpy(bytes + second, &draw, sizeof(draw));
		return;
	}
	draw.instance_count += next.instance_count;
	memcpy(bytes + second, &draw, sizeof(draw));
	memmove(bytes + first, bytes + second, list->head - second);
	list->head -= second - first;
}

static void early_copy(vrx_t2cmd_list_t *list, uint8_t *bytes)
{
	size_t  pass = find(list, VRX_T2OP_BEGIN_GRAPH_PASS, 0);
	size_t  copy = find(list, VRX_T2OP_COPY_BUFFER, 0) - sizeof(vrx_t2cmd_op_t);
	uint8_t transfer[sizeof(vrx_t2cmd_copy_buffer_t) + 2 * sizeof(vrx_t2cmd_op_t)];
	CHECK(pass < copy && copy + sizeof(transfer) <= list->head);
	memcpy(transfer, bytes + copy, sizeof(transfer));
	memmove(bytes + pass + sizeof(transfer), bytes + pass, copy - pass);
	memcpy(bytes + pass, transfer, sizeof(transfer));
}

void exercise(const DrawResult *result, Mutation change)
{
	const vrx_t2cmd_list_t *list     = result->list;
	const RefAnswers       *answers  = result->answers;
	const Profile          *profile  = result->profile;
	const Expansion        *original = result->original;
	const char             *excess   = NULL;
	uint8_t                 bytes[ARENA], staging[ARENA];
	vrx_t2cmd_list_t        modified = *list;
	vrx_gring_allocator_t   ring     = *list->ring;
	CHECK(list->head <= sizeof(bytes) && list->staging_size <= sizeof(staging));
	memcpy(bytes, list->buffer, list->head);
	memcpy(staging, ring.mapped_base, list->staging_size);
	ring.mapped_base = staging;
	modified.buffer  = bytes;
	modified.ring    = &ring;
	RefVerdict why   = REF_WRONG_TRACE;
	switch (change) {
	case CHANGE_SEQUENCE:
	case RESET_LOCAL:
	case CHANGE_OWNER: {
		vrx_instance_record_t rec;
		uint8_t              *ptr = record(&modified, change == RESET_LOCAL ? 3 : 0);
		memcpy(&rec, ptr, sizeof(rec));
		if (change == CHANGE_SEQUENCE)
			rec.sequence = 5;
		else if (change == CHANGE_OWNER)
			rec.byte_offset ^= REF_CELLS * STRIDE;
		else {
			CHECK(rec.local_id == 2);
			rec.local_id = 0;
		}
		memcpy(ptr, &rec, sizeof(rec));
		break;
	}
	case CHANGE_BASE: {
		vrx_t2cmd_instance_index_offset_t push;
		size_t                            first  = find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, 0);
		size_t                            second = find(list, VRX_T2OP_PUSH_LOGICAL_ID_OFFSET, 1);
		memcpy(bytes + second, bytes + first, sizeof(push));
		break;
	}
	case CHANGE_MESH: {
		vrx_t2cmd_bind_buffer_t bind;
		size_t                  at = find(list, VRX_T2OP_BIND_VERTEX_BUFFER, 0);
		memcpy(&bind, bytes + at, sizeof(bind));
		bind.slice.byte_offset = TRIANGLE;
		memcpy(bytes + at, &bind, sizeof(bind));
		break;
	}
	case CHANGE_LOAD: {
		vrx_t2cmd_graph_pass_t pass;
		size_t                 at = find(list, VRX_T2OP_BEGIN_GRAPH_PASS, 1);
		memcpy(&pass, bytes + at, sizeof(pass));
		CHECK(pass.pass.color.load == VRX_CLEAR);
		pass.pass.color.load = VRX_LOAD;
		memcpy(bytes + at, &pass, sizeof(pass));
		break;
	}
	case CHANGE_GROUP: {
		vrx_t2cmd_graph_group_t marker;
		size_t                  at = find(list, VRX_T2OP_NEXT_GRAPH_GROUP, 0);
		memcpy(&marker, bytes + at, sizeof(marker));
		marker.work += 10;
		memcpy(bytes + at, &marker, sizeof(marker));
		break;
	}
	case REVERSE_EFFECTS:
	case SWAP_INDEPENDENT: {
		uint8_t              *x = record(&modified, 0), *y = record(&modified, 1);
		vrx_instance_record_t tmp;
		memcpy(&tmp, x, sizeof(tmp));
		memcpy(x, y, sizeof(tmp));
		memcpy(y, &tmp, sizeof(tmp));
		break;
	}
	case EARLY_COPY:
		early_copy(&modified, bytes);
		break;
	case SPLIT_LEGAL:
		/* Replace one combined draw with two individual calls over
		 * the same contiguous bytes. Only efficiency should fail. */
		split_draw(&modified, bytes);
		++modified.stats.emitted_draws;
		--modified.stats.batches;
		++modified.stats.uploads.tables;
		++modified.stats.requested_copies;
		excess = "draws";
		break;
	case SPLIT_FIXED:
		split_draw(&modified, bytes);
		why = REF_BAD_CUT;
		break;
	case REBIND_MATERIAL: {
		size_t at   = find(list, VRX_T2OP_BIND_MATERIAL, 0);
		size_t size = sizeof(vrx_t2cmd_bind_handle_t);
		insert(&modified, bytes, at, size);
		memcpy(bytes + at, bytes + at + size, size);
		++modified.stats.material_changes;
		excess = "material_binds";
		break;
	}
	case SPLIT_UPLOAD:
		split_upload(&modified, bytes);
		++modified.stats.emitted_copies;
		excess = "uploads";
		break;
	case RECUT:
	case MERGE_OVER_LIMIT:
	case REMOVE_BREAK:
		change_cut(&modified, bytes, change == RECUT);
		why = change == MERGE_OVER_LIMIT ? REF_UNSUPPORTED : REF_BAD_CUT;
		break;
	}
	Expansion observed;
	decode(&modified, result->device, &observed);
	const RefTrace *before = &original->trace, *after = &observed.trace;
	CHECK(before->noutputs == 1 && after->noutputs == 1);
	for (int c = 0; c < REF_CELLS; ++c) {
		RefCell x = before->output[0].cell[c], y = after->output[0].cell[c];
		CHECK(x.value == y.value && x.version == y.version && x.writer == y.writer);
	}
	if (change == SWAP_INDEPENDENT || change == RECUT || excess) {
		RefVerdict legal = ref_check(answers, after, observed.cuts);
		CHECK(legal == REF_OK || legal == REF_NONMINIMAL);
		Counts     limit = bounds(matching_order(answers, after), answers->minimum, profile);
		Difference d     = check_counts(profile, &limit, &observed);
		CHECK(!check_counters(profile, &observed, &modified.stats).field);
		if (!excess) {
			if (change == SWAP_INDEPENDENT)
				CHECK(after->run[0].step.name == before->run[1].step.name);
			else
				CHECK(legal == REF_OK && original->cuts != observed.cuts);
			CHECK(!d.field);
		} else {
			if (change == SPLIT_LEGAL)
				CHECK(legal == REF_NONMINIMAL && ref_check(answers, after, original->cuts) == REF_OK);
			else
				CHECK(original->cuts == observed.cuts);
			count_fault(d, excess);
		}
		return;
	}
	if (change == EARLY_COPY) {
		RefCell old = before->run[0].read[0][2][PATCH_CELL], wrong = after->run[1].read[0][2][PATCH_CELL];
		CHECK(old.value == wrong.value && old.version == FIRST && wrong.version == PATCH && wrong.writer == PATCH_OP);
	}
	if (change == REVERSE_EFFECTS) {
		CHECK(after->nevents == 4 && after->event[1].effect.kind == EFFECT_EVENT);
		CHECK(after->event[1].op == before->event[3].op && after->event[3].op == before->event[1].op);
	}
	if (change == REMOVE_BREAK) {
		CHECK(ref_check(answers, before, observed.cuts) == REF_BAD_CUT);
		/* A merge across a marker loses the group. In the alternate
		 * order (1 | 2 3) it also loses the second material. */
		if (before->run[0].step.parameter[3] != before->run[1].step.parameter[3] ||
		    before->run[0].step.parameter[1] != before->run[1].step.parameter[1])
			why = REF_WRONG_TRACE;
	}
	if (why == REF_BAD_CUT || why == REF_UNSUPPORTED)
		CHECK(ref_check(answers, after, original->cuts) == REF_OK);
	reject_fault(answers, &observed, why);
}
