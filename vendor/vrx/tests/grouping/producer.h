/* Included only by the experimental build of the draw fixtures. Keep
 * reference construction, command decoding and fault injection unchanged. */
#include "early.h"
#include "backend/internal.h"

static bool share(const Case *c, Path path, Draw a, Draw b)
{
	return !a.indivisible && !b.indivisible && !(a.flags & VRX_SIDE_EFFECT) && !b.flags &&
	       group(c, path, a) == group(c, path, b) && selected(c, a) == selected(c, b) &&
	       a.mesh == b.mesh && a.pipeline == b.pipeline && a.material == b.material && a.depth == b.depth;
}

/* Producers receive reverse declarations. Sort each local list, then
 * merge by sequence. Concatenation is an independent control. */
static bool merge_inputs(const Case *c, Layout layout, vrx_frame_t *frame, Draw *ordered)
{
	Draw     lane[3][REF_OPS];
	unsigned used[3] = {0}, head[3] = {0};
	for (unsigned i = c->n; i-- > 0;) {
		unsigned w = worker(frame, layout, i, c->n).worker - frame->recording->workers;
		unsigned j = used[w]++;
		while (j && lane[w][j - 1].sequence > c->draw[i].sequence) {
			lane[w][j] = lane[w][j - 1];
			--j;
		}
		lane[w][j] = c->draw[i];
	}
	for (unsigned i = 0; i < c->n; ++i) {
		unsigned best = 3;
		for (unsigned w = 0; w < 3; ++w)
			if (head[w] < used[w] && (best == 3 || lane[w][head[w]].sequence < lane[best][head[best]].sequence))
				best = w;
		CHECK(best < 3);
		ordered[i] = lane[best][head[best]++];
		if (i && ordered[i - 1].sequence == ordered[i].sequence)
			return false;
	}
	/* Project both products onto each state key. On the four equal
	 * selections, both noncontiguous layouts must expose the bad merge. */
	bool differs = false;
	for (unsigned i = 0; i < c->n; ++i) {
		unsigned k = 0;
		for (unsigned w = 0; w < 3; ++w)
			for (unsigned j = 0; j < used[w]; ++j) {
				Draw d = lane[w][j];
				if (!share(c, EXPLICIT, ordered[i], d))
					continue;
				while (k < c->n && !share(c, EXPLICIT, ordered[i], ordered[k]))
					++k;
				CHECK(k < c->n);
				differs |= ordered[k++].sequence != d.sequence;
			}
	}
	if (layout == CONTIGUOUS)
		CHECK(!differs);
	if (c->scenario == REPEATED)
		CHECK(differs == (layout != CONTIGUOUS));
	return true;
}

static bool compact_record(const Case *c, Path path, Layout layout, vrx_frame_t *frame,
vrx_geometry_t mesh, const vrx_gring_slice_t arrays[2])
{
	Draw source[REF_OPS], ordered[REF_OPS];
	if (!merge_inputs(c, layout, frame, source))
		return false;
	/* Stable counting in intervals at equal depth. In the unordered
	 * comparison refine the state key by the fixture's exact mesh ID. */
	for (unsigned i = 0; i < c->n;) {
		unsigned end = i + 1;
		while (end < c->n && !(source[i].flags & VRX_SIDE_EFFECT) && !source[i].indivisible && !source[end].indivisible && !source[end].flags &&
		       group(c, path, source[end]) == group(c, path, source[i]) && source[end].depth == source[i].depth)
			++end;
		unsigned key[REF_OPS], counts[128] = {0}, cursor[128];
		for (unsigned j = i; j < end; ++j) {
			Draw d = source[j];
			key[j] = (c->order == VRX_PHASE_UNORDERED || c->order == VRX_PHASE_OPAQUE) ?
			         (d.pipeline * 16 + d.material) * 2 + (c->order == VRX_PHASE_UNORDERED ? d.mesh : 0) :
			         0;
			++counts[key[j]];
		}
		early_prefix(counts, cursor, 128);
		for (unsigned j = i; j < end; ++j)
			ordered[i + cursor[key[j]]++] = source[j];
		/* A cut belongs to the interval even when its first item moves. */
		for (unsigned j = i; j < end; ++j)
			ordered[j].flags = (ordered[j].flags & VRX_SIDE_EFFECT) | (j == i ? source[i].flags & VRX_BOUNDARY_BEFORE : 0);
		i = end;
	}
	for (unsigned i = 0; i < c->n;) {
		Draw     d   = ordered[i];
		unsigned end = i + 1;
		while (end < c->n && share(c, path, d, ordered[end]))
			++end;
		EarlyMember members[REF_OPS];
		for (unsigned j = i; j < end; ++j)
			members[j - i] = (EarlyMember){ordered[j].sequence, ordered[j].slot % REF_CELLS, ordered[j].count};
		vrx_encoder_t enc   = worker(frame, layout, i, c->n);
		bool          list  = !d.indivisible && !(d.flags & VRX_SIDE_EFFECT);
		uint32_t      flags = VRX_GCMD_INDEXED_LOGICAL_IDS | (d.indivisible ? 0 : VRX_GCMD_INDEXED_BATCHABLE);
		/* The header carries a physical tie rank. The shader observes
		 * the original member IDs, including across header boundaries. */
		uint32_t rank = source[i].sequence;
		if (path != EXPLICIT) {
			vrx_graph_indexed_t input = {.id = group(c, path, d), .mesh = {VERTICES, INDICES}, .vertex_range = {3 * d.mesh, 3}, .instances = selected(c, d), .flags = flags, .bindings = {.slots = {d.pipeline, d.material}, .sequence = rank, .flags = d.flags, .depth = d.depth}};
			if (list)
				CHECK(early_record(enc, &input, (vrx_draw_t){0}, NULL, members, end - i));
			else {
				input.instance_range = (vrx_elements_t){d.slot % REF_CELLS, d.count};
				CHECK(vrx_graph_draw_indexed(enc, &input));
			}
		} else {
			vrx_gring_slice_t  a              = arrays[d.slot / REF_CELLS];
			vrx_gcmd_indexed_t cmd            = {.geometry = mesh, .instances = a.destination, .instance_owner = a.instance_owner, .instance_count = d.count, .flags = flags};
			cmd.geometry.vertices.byte_offset = d.mesh * TRIANGLE;
			cmd.geometry.vertices.byte_size   = TRIANGLE;
			vrx_draw_t meta                   = {.sequence = rank, .pipeline = d.pipeline, .material = d.material, .flags = d.flags, .depth = d.depth};
			if (list)
				CHECK(early_record(enc, NULL, meta, &cmd, members, end - i));
			else {
				cmd.instances.byte_offset += (d.slot % REF_CELLS) * STRIDE;
				cmd.instances.byte_size = d.count * STRIDE;
				CHECK(vrx_encoder_indexed(enc, meta, &cmd));
			}
		}
		i = end;
	}
	return true;
}

static void compact_check(const Case *c, Path path, vrx_compile_mode_t mode, vrx_backend_t *b, vrx_t2cmd_list_t *list, const Expansion *actual, const vrx_frame_t *frame)
{
	CHECK(b->ring.uploads->selection_count == c->n);
	vrx_validated_frame_t checked;
	CHECK(!vrx_validate_commands(b, list, &checked));
	if (c->scenario == RELAXED && mode == VRX_COMPILE_OPTIMIZED)
		CHECK(actual->batches == 2 && actual->trace.run[1].step.name == 3);
	if (c->scenario == UI)
		CHECK(actual->batches == 3);
	if (c->scenario == REPEATED || c->scenario == MEMBER_SPLIT || c->scenario == GAPS)
		CHECK(list->stats.input_draws == 1 && list->stats.t1_bytes == 80 + early_bytes(c->n));
	if (c->scenario == MEMBER_SPLIT || c->scenario == OWNERS) {
		const vrx_upload_plan_t *p     = b->ring.uploads;
		uint32_t                 index = c->scenario == MEMBER_SPLIT ? 3 : 0;
		vrx_instance_record_t   *r     = (void *)(b->ring.mapped_base + p->requests[p->producers.count].source_offset);
		vrx_instance_record_t    saved = r[index];
		if (index)
			r[index].local_id = 0;
		else
			r[index].byte_offset ^= REF_CELLS * STRIDE;
		CHECK(vrx_validate_commands(b, list, &checked) && b->ring.mapped_base);
		r[index] = saved;
		CHECK(!vrx_validate_commands(b, list, &checked));
	}
	if (c->scenario == GAPS && path == GRAPH) {
		/* The plan permits only elements 0 and 3. Fresh analysis must
		 * expose precisely the same reads even though they share T1. */
		vrx_logical_t *expanded = vrx_expand_recording(frame->recording->joined);
		CHECK(expanded && expanded->desc->work_count == 1);
		unsigned                mask = 0;
		const vrx_work_group_t *g    = expanded->groups;
		for (unsigned i = 0; i < g->access_count; ++i) {
			const vrx_access_t *a = &g->accesses[i];
			if (a->role != VRX_ACCESS_STORAGE)
				continue;
			CHECK(a->version == FIRST && a->range.buffer.byte_size == STRIDE);
			mask |= 1u << (a->range.buffer.byte_offset / STRIDE);
		}
		CHECK(mask == 9);
		vrx_logical_free(expanded);
	}
}

/* Compile a legal group again after damaging just its second selection.
 * Check both the owner limit and the stricter plan read permission. */
static void reject_member(vrx_frame_t *frame, Layout layout, Path path, vrx_compile_mode_t mode, vrx_t2cmd_list_t *list)
{
	vrx_worker_t *w = worker(frame, layout, 0, 2).worker;
	EarlyList    *g = (void *)early_list((vrx_packet_t *)w->arena);
	CHECK(g->length == 2 && g->member[1].first == 3);
	g->member[1].first = REF_CELLS;
	CHECK(!vrx_frame_compile(frame, list, mode) && !list->head);
	if (path == PLAN) {
		g->member[1].first = 1;
		CHECK(!vrx_frame_compile(frame, list, mode) && !list->head && strstr(vrx_logical_error(), "undeclared plan draw read"));
	}
	g->member[1].first = 3;
	CHECK(vrx_frame_compile(frame, list, mode));
}
