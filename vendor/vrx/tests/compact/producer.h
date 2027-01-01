#include <runs.h>
#include "backend/internal.h"
#include "../grouping/merge.h"
#include <stdlib.h>

/* Equal-depth state runs only. Never refine an unordered key by mesh.
 * The distributed case has one opaque interval and two materials. */
static bool record_runs(const Case *c, Path path, Layout layout, vrx_frame_t *frame,
vrx_geometry_t mesh, const vrx_gring_slice_t arrays[RESERVATIONS])
{
	Draw input[REF_OPS], ordered[REF_OPS];
	bool scatter = c->scenario == DISTRIBUTION;
	if (!merge_inputs(c, layout, frame, input))
		return false;
	if (scatter) {
		unsigned at = 0;
		for (unsigned m = 0; m < 2; ++m)
			for (unsigned i = 0; i < c->n; ++i)
				if (input[i].material == m)
					ordered[at++] = input[i];
		CHECK(at == c->n);
	} else
		memcpy(ordered, input, c->n * sizeof(*input));
	for (unsigned i = 0; i < c->n;) {
		Draw     d   = ordered[i];
		unsigned end = i + 1;
		while (end < c->n && share(c, path, d, ordered[end]))
			++end;
		Member members[REF_OPS];
		for (unsigned j = i; j < end; ++j)
			members[j - i] = (Member){ordered[j].sequence, ordered[j].slot % REF_CELLS, ordered[j].count};
		vrx_encoder_t       e     = worker(frame, layout, i, c->n);
		uint32_t            flags = VRX_GCMD_INDEXED_LOGICAL_IDS | (d.indivisible ? 0 : VRX_GCMD_INDEXED_BATCHABLE);
		vrx_draw_t          meta  = {.sequence = input[i].sequence, .pipeline = d.pipeline, .material = d.material, .depth = d.depth, .flags = d.flags};
		vrx_graph_indexed_t graph, *g  = NULL;
		vrx_gcmd_indexed_t  draw, *cmd = NULL;
		if (path == EXPLICIT) {
			vrx_gring_slice_t a                = arrays[d.slot / REF_CELLS];
			cmd                                = &draw;
			draw                               = (vrx_gcmd_indexed_t){.geometry = mesh, .instances = a.destination, .instance_owner = a.instance_owner, .flags = flags};
			draw.geometry.vertices.byte_offset = d.mesh * TRIANGLE;
			draw.geometry.vertices.byte_size   = TRIANGLE;
		} else {
			g     = &graph;
			graph = (vrx_graph_indexed_t){.id = group(c, path, d), .mesh = {VERTICES, INDICES}, .vertex_range = {3 * d.mesh, 3}, .instances = selected(c, d), .flags = flags, .bindings = {.slots = {d.pipeline, d.material}, .sequence = meta.sequence, .flags = d.flags, .depth = d.depth}};
		}
		if (c->scenario == GAPS) {
			/* The last member crosses the 1 KiB payload budget. No
			 * header or graph event may survive a failed reservation. */
			Member over[80];
			for (unsigned j = 0; j < 80; ++j)
				over[j] = (Member){j + 1, 0, 1};
			RunInput full = {over, 80, false};
			CHECK(!(g ? vrx_graph_draw_run(e, g, full) : vrx_encoder_run(e, meta, cmd, full)));
			CHECK(!e.worker->count && !e.worker->bytes);
		}
		RunInput selection = {members, end - i, scatter};
		CHECK(g ? vrx_graph_draw_run(e, g, selection) : vrx_encoder_run(e, meta, cmd, selection));
		i = end;
	}
	return true;
}

static void check_runs(const Case *c, Path path, Layout layout, vrx_frame_t *frame, vrx_t2cmd_list_t *list, vrx_backend_t *b)
{
	vrx_validated_frame_t checked;
	CHECK(!vrx_validate_commands(b, list, &checked));
	CHECK(b->ring.uploads->selection_count == c->n);
	if (c->scenario == REPEATED || c->scenario == MEMBER_SPLIT || c->scenario == GAPS)
		CHECK(list->stats.input_draws == 1 && list->stats.t1_bytes == 80 + run_bytes(c->n));
	/* Submission must independently notice a different owner, reset
	 * local ID, sequence, or nonzero reserved word at every position. */
	const vrx_upload_plan_t *plan    = b->ring.uploads;
	vrx_instance_record_t   *records = (void *)vrx_record_address(&b->ring, plan->requests[plan->producers.count].source_offset);
	for (uint32_t i = 0; i < list->stats.instances; ++i) {
		vrx_instance_record_t saved = records[i];
		records[i].byte_offset ^= REF_CELLS * STRIDE;
		CHECK(vrx_validate_commands(b, list, &checked));
		records[i] = saved;
		records[i].sequence ^= 1;
		CHECK(vrx_validate_commands(b, list, &checked));
		records[i] = saved;
		records[i].local_id ^= 1;
		CHECK(vrx_validate_commands(b, list, &checked));
		records[i]          = saved;
		records[i].reserved = 1;
		CHECK(vrx_validate_commands(b, list, &checked));
		records[i] = saved;
	}
	CHECK(b->ring.mapped_base && !vrx_validate_commands(b, list, &checked));
	if (c->scenario == GAPS || c->scenario == SEAM || c->scenario == RUN_CUT || c->scenario == DISTRIBUTION) {
		vrx_packet_t *p   = (void *)worker(frame, layout, 0, c->n).worker->arena;
		Run          *run = (void *)run_of(p);
		p->flags &= ~RUN_PACKET;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		p->flags |= RUN_PACKET;
		CHECK(run->length == 2);
		Member saved = run->members[1];
		run->length  = 0;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		run->length = UINT32_MAX;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		run->length = 2;
		/* Keep the two headers distinct. Duplicate an ID hidden in
		 * another header, or a duplicate inside the only header. */
		run->members[1].sequence = c->scenario == GAPS ? 1 : (c->scenario == DISTRIBUTION ? 2 : 3);
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		run->members[1]       = saved;
		run->members[1].count = 0;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		run->members[1].count = UINT32_MAX;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		run->members[1]       = saved;
		run->members[1].first = REF_CELLS;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		run->members[1] = saved;
		p->flags |= VRX_SIDE_EFFECT;
		CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
		p->flags &= ~VRX_SIDE_EFFECT;
		if (c->scenario == GAPS) {
			p->flags |= DISTRIBUTED;
			CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
			p->flags &= ~DISTRIBUTED;
		}
		if (c->scenario == GAPS && path == PLAN) {
			run->members[1].first = 1;
			CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head && strstr(vrx_logical_error(), "undeclared plan draw read"));
			run->members[1] = saved;
		}
		if (c->scenario == DISTRIBUTION) {
			p->depth = 1;
			CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
			p->depth = 0;
			p->flags |= VRX_BOUNDARY_BEFORE;
			CHECK(!vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !list->head);
			p->flags &= ~VRX_BOUNDARY_BEFORE;
		}
		CHECK(vrx_frame_compile(frame, list, VRX_COMPILE_OPTIMIZED, NULL) && !vrx_validate_commands(b, list, &checked));
	}
	if (c->scenario == GAPS && path == GRAPH) {
		vrx_logical_t *expanded = vrx_expand_recording(frame->recording);
		CHECK(expanded && expanded->desc->work_count == 1);
		unsigned                mask = 0, reads = 0;
		const vrx_work_group_t *g = expanded->groups;
		for (unsigned i = 0; i < g->access_count; ++i) {
			const vrx_access_t *a = &g->accesses[i];
			if (a->role != VRX_ACCESS_STORAGE)
				continue;
			CHECK(a->version == FIRST && a->range.buffer.byte_size == STRIDE);
			mask |= 1u << (a->range.buffer.byte_offset / STRIDE);
			++reads;
		}
		CHECK(mask == 9 && reads == 2);
		vrx_logical_free(expanded);
	}
}

/* Exercise both draw APIs against the same valid inputs, before and after
 * other workers publish. A failed draw cannot consume a header or tail. */
static void reject_draw(vrx_encoder_t e, Path path, bool runs, vrx_geometry_t mesh, const vrx_gring_slice_t *array)
{
	vrx_worker_t *w      = e.worker;
	size_t        bytes  = w->bytes;
	uint32_t      count  = w->count;
	Member        member = {1, 0, 1};
	RunInput      input  = {&member, 1, false};
	if (path == EXPLICIT) {
		vrx_gcmd_indexed_t cmd  = {.geometry = mesh, .instances = array->destination, .instance_owner = array->instance_owner, .instance_count = 1, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS};
		vrx_draw_t         meta = {.sequence = 1};
		if (runs) {
			CHECK(!vrx_encoder_indexed(e, meta, &cmd));
			CHECK(!vrx_encoder_array(e, meta, &(vrx_gcmd_array_t){.geometry.vertices = mesh.vertices, .instance_count = 1}));
		} else {
			CHECK(!vrx_encoder_run(e, meta, &cmd, input));
			meta.flags = RUN_PACKET;
			CHECK(!vrx_encoder_indexed(e, meta, &cmd));
		}
	} else {
		vrx_graph_indexed_t g = {.id = 10, .bindings.sequence = 1, .mesh = {VERTICES, INDICES}, .instances = FIRST, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS};
		if (runs) {
			CHECK(!vrx_graph_draw_indexed(e, &g));
			CHECK(!vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 10, .vertices = VERTICES}));
			g.arguments = FIRST;
			CHECK(!vrx_graph_draw_indexed(e, &g) && !vrx_graph_draw_run(e, &g, input));
		} else {
			CHECK(!vrx_graph_draw_run(e, &g, input));
			g.bindings.flags = RUN_PACKET;
			CHECK(!vrx_graph_draw_indexed(e, &g));
		}
	}
	CHECK(w->bytes == bytes && w->count == count);
}
