#include "plan.h"
#include "../resources/compute.h"
#include "vrx/vrx_graph.h"
#include <stdlib.h>
#include <string.h>

/* The backend provides one frame image. Resolve versions against that
 * identity before allowing a load, a sampled binding or a terminal use. */
static bool same_view(vrx_texture_view_t a, vrx_texture_view_t b)
{
	return a.texture.id == b.texture.id && a.first_mip == b.first_mip && a.mip_count == b.mip_count &&
	       a.first_layer == b.first_layer && a.layer_count == b.layer_count && a.aspects == b.aspects;
}

static bool inputs(const vrx_recording_t *r)
{
	const vrx_logical_desc_t    *d    = r->graph;
	const vrx_gring_allocator_t *ring = r->transforms->ring;
	/* T1 group indices are meaningful only in the work table indexed at begin. */
	if (d->work_count != r->group_count)
		return vrx_logical_fail("work count changed during recording", NULL, 0, NULL, 0);
	for (uint32_t i = 0; i < r->group_count; ++i) {
		const vrx_work_t *w = d->work + r->work[i].index;
		if (w->id != r->work[i].id)
			return vrx_logical_fail("work identity changed during recording", w, 0, NULL, 0);
	}
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = d->versions + i;
		if (v->write.ring && (v->write.ring != ring || v->origin != VRX_HOST_WRITE || v->write.revision))
			return vrx_logical_fail("expected joined producer version", NULL, v->id, NULL, 0);
		if (v->extent.kind != VRX_BUFFER_RANGE || v->origin == VRX_HOST_WRITE)
			continue;
		for (unsigned j = 0; j < VRX_FRAME_ARENAS; ++j)
			if (v->extent.buffer.buffer.id == ring->uploads->buffers[j].id &&
			    (v->origin != VRX_PRODUCED || !vrx_uploads_cover(ring->uploads, j, v->extent.buffer)))
				return vrx_logical_fail("frame buffer requires producer version or covered result", NULL, v->id, NULL, 0);
	}
	return true;
}

static bool matches(const vrx_packet_t *p, const vrx_logical_draw_t *d, const vrx_bindings_t *managed, const vrx_snapshot_t *s)
{
	if (p->sequence != d->sequence || p->flags != d->flags)
		return false;
	if (managed) {
		if (!vrx_pool_matches(&managed->pipelines, p->pipeline, d->handles.pipeline.id) ||
		    !vrx_pool_matches(&managed->materials, p->material, d->handles.material.id))
			return false;
	} else if (p->pipeline != d->slots.pipeline || p->material != d->slots.material)
		return false;

	const vrx_device_t   *device = &s->device;
	vrx_pipeline_inputs_t pipeline;
	vrx_material_views_t  material;
	bool                  indexed = p->tag == VRX_INDEXED;
	if (!device->pipeline(device->context, p->pipeline, &pipeline) ||
	    !device->material(device->context, p->material, &material) ||
	    material.count != d->material.count || (material.count && !material.views) ||
	    (pipeline.stride && (pipeline.stride != d->geometry.vertex_stride || pipeline.indexed != indexed || pipeline.samplers != material.count)))
		return false;
	for (uint32_t i = 0; i < material.count; ++i)
		if (!same_view(material.views[i], d->material.views[i]))
			return false;

	if (!indexed) {
		const vrx_gcmd_array_t *a = vrx_payload(p);
		return !d->matrices && !d->indexed_flags && a->instance_count == d->instance_count && vrx_same_geometry(&a->geometry, &d->geometry);
	}
	const vrx_indexed_packet_t *a        = vrx_payload(p);
	vrx_buffer_slice_t          matrices = {s->uploads->buffers[VRX_FRAME_STORAGE], a->matrix_offset, a->matrix_bytes};
	return a->flags == d->indexed_flags && a->instance_count == d->instance_count &&
	       vrx_same_geometry(&a->geometry, &d->geometry) && vrx_same_slice(matrices, d->transforms);
}

/* Check the complete joined recording before removing dead branches.
 * The two existing compiler spans suffice for both sequence ordering and
 * the later permutation into live execution order. */
static bool check_groups(vrx_schedule_t *s, const vrx_logical_t *logical, const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	const vrx_logical_desc_t *d = logical->desc;
	for (uint32_t i = 0; i < d->pass_count; ++i) {
		const vrx_logical_pass_t *pass = d->passes + i;
		for (uint32_t j = 0; j < pass->phase_count; ++j) {
			const vrx_logical_phase_t *phase = pass->phases + j;
			uint64_t                   next  = 0;
			for (uint32_t k = 0; k < phase->group_count; ++k) {
				uint32_t          group = vrx_work_index(logical, phase->groups[k]);
				const vrx_work_t *w     = d->work + group;
				uint32_t          first = s->offsets[group], n = s->offsets[group + 1] - first;
				if (n != w->render->draw_count)
					return vrx_logical_fail("recorded draw count mismatch", w, 0, NULL, 0);
				if (!n)
					continue;
				vrx_phase_plan_t span = {.entries = s->entries + first, .scratch = s->scratch + first, .count = n};
				uint64_t         varying;
				if (!vrx_sequence(&span, &varying) || span.entries->packet->sequence < next)
					return vrx_logical_fail("conflicting phase sequence", w, 0, NULL, 0);
				for (uint32_t a = 0; a < n; ++a) {
					const vrx_logical_draw_t *draw = w->render->draws + a;
					if (!matches(span.entries[a].packet, draw, r->bindings, snapshot))
						return vrx_logical_fail("recorded draw differs from declaration", w, draw->vertices, NULL, draw->matrices);
				}
				next = (uint64_t)span.entries[n - 1].packet->sequence + 1;
				if (span.entries != s->entries + first)
					memcpy(s->entries + first, span.entries, n * sizeof(*s->entries));
			}
		}
	}
	return true;
}

static bool reserve(vrx_schedule_t *s, uint32_t count)
{
	if (count <= s->graph_capacity)
		return true;
	vrx_pass_t *passes = realloc(s->graph_passes, count * sizeof(*passes));
	if (!passes)
		return false;
	s->graph_passes          = passes;
	vrx_phase_desc_t *phases = realloc(s->graph_phases, count * sizeof(*phases));
	if (!phases)
		return false;
	s->graph_phases   = phases;
	s->graph_capacity = count;
	return true;
}

/* Explicit order survives culling. End a merge interval before any
 * successor of such an edge, even for adjacent disjoint writes. */
static bool order_boundary(const vrx_graph_t *graph, vrx_work_id_t id)
{
	size_t lo = 0, hi = graph->dependency_count;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		if (graph->dependencies[mid].before < id)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (; lo < graph->dependency_count && graph->dependencies[lo].before == id; ++lo)
		if (graph->dependencies[lo].reasons & VRX_DEP_ORDER)
			return true;
	return false;
}

/* Preserve every live group at its exact index in the graph schedule. */
static bool lower(vrx_schedule_t *s, const vrx_logical_t *logical, const vrx_graph_t *graph, const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	vrx_upload_plan_t *plan    = r->transforms->ring->uploads;
	uint32_t           renders = 0;
	for (uint32_t i = 0; i < graph->live_count; ++i)
		renders += graph->schedule[i]->work->kind == VRX_WORK_RENDER;
	if (graph->live_count > plan->operation_capacity) {
		vrx_operation_t *p = realloc(plan->operations, graph->live_count * sizeof(*p));
		if (!p)
			return vrx_logical_fail("operation schedule allocation failed", NULL, 0, NULL, 0);
		plan->operations         = p;
		plan->operation_capacity = graph->live_count;
	}
	plan->operation_count = graph->live_count;
	if (!reserve(s, renders))
		return vrx_logical_fail("graph schedule allocation failed", NULL, 0, NULL, 0);
	vrx_texture_view_t target = {.mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR};
	vrx_version_id_t   stored = 0;
	uint32_t           count = 0, passes = 0;
	bool               join = false;
	for (uint32_t i = 0; i < graph->live_count; ++i) {
		const vrx_work_group_t *group = graph->schedule[i];
		const vrx_work_t       *w     = group->work;
		vrx_operation_t        *op    = plan->operations + i;
		op->kind                      = w->kind;
		if (w->scratch_bytes || group->requirements != (w->kind == VRX_WORK_COMPUTE ? VRX_REQUIRE_COMPUTE : 0))
			return vrx_logical_fail("unsupported live operation", w, 0, NULL, 0);
		if (w->kind == VRX_WORK_COPY) {
			const vrx_access_t *a   = group->accesses;
			vrx_buffer_slice_t  src = a[0].range.buffer, dst = a[1].range.buffer;
			if (!vrx_registry_pin_copy(r->resources, src, dst))
				return vrx_logical_fail("invalid scheduled buffer copy", w, a[0].version, NULL, a[1].version);
			op->copy = (vrx_scheduled_copy_t){.source = src, .destination = dst, .join_previous = join && !group->observable};
			join     = !group->observable && !order_boundary(graph, w->id);
			continue;
		}
		join = false;
		if (w->kind == VRX_WORK_COMPUTE) {
			if (w->prefix || !vrx_pin_dispatch(r->resources, snapshot->device.compute, group, &op->dispatch))
				return vrx_logical_fail("invalid compute pipeline, group count or storage bindings", w, 0, NULL, 0);
			continue;
		}
		if (w->access_count || w->render->attachment_count != 1)
			return vrx_logical_fail("unsupported live operation", w, 0, NULL, 0);
		const vrx_attachment_t *a = w->render->attachments;
		if (!passes)
			target.texture = a->view.texture;
		if (!target.texture.id || !same_view(a->view, target))
			return vrx_logical_fail("expected one frame color target", w, a->output, NULL, 0);
		if (a->load == VRX_LOAD && a->input != stored)
			return vrx_logical_fail("selected attachment version is not stored", w, a->input, NULL, stored);
		for (size_t j = 0; j < group->access_count; ++j) {
			const vrx_access_t *use = group->accesses + j;
			if (use->role == VRX_ACCESS_SAMPLED && use->range.texture.texture.id == target.texture.id)
				return vrx_logical_fail("cannot sample frame color", w, use->version, NULL, 0);
		}
		stored                       = a->store == VRX_STORE ? a->output : 0;
		vrx_color_attachment_t color = {.load = a->load, .store = a->store};
		memcpy(color.clear, a->clear, sizeof(color.clear));
		op->render.work           = w->id;
		op->render.color          = color;
		s->graph_passes[passes]   = (vrx_pass_t){color, passes, 1};
		s->graph_phases[passes++] = (vrx_phase_desc_t){group->order};
		uint32_t n                = w->render->draw_count;
		if (n) {
			uint32_t first = s->offsets[group - logical->groups];
			memcpy(s->scratch + count, s->entries + first, n * sizeof(*s->entries));
			count += n;
		}
	}
	for (uint32_t i = 0; i < logical->desc->root_count; ++i) {
		vrx_version_id_t     id = logical->desc->roots[i].version;
		const vrx_version_t *v  = logical->desc->versions + vrx_version_index(logical, id);
		if (v->extent.kind == VRX_BUFFER_RANGE && v->origin == VRX_PRODUCED && vrx_registry_gpu_range(r->resources, v->extent.buffer))
			continue;
		if (id != stored)
			return vrx_logical_fail("unavailable frame output", NULL, id, NULL, stored);
	}

	/* All declaration offsets have now been consumed. Publish only live
	 * spans to phase jobs, ordered table allocation and the T2 writer. */
	vrx_entry_t *tmp = s->entries;
	s->entries       = s->scratch;
	s->scratch       = tmp;
	s->passes        = s->graph_passes;
	s->phases        = s->graph_phases;
	s->pass_count = s->phase_count = passes;
	s->count                       = count;
	s->offsets[0]                  = 0;
	uint32_t phase                 = 0;
	for (uint32_t i = 0; i < graph->live_count; ++i) {
		const vrx_work_t *w = graph->schedule[i]->work;
		if (w->kind == VRX_WORK_RENDER) {
			s->offsets[phase + 1] = s->offsets[phase] + w->render->draw_count;
			++phase;
		}
	}
	return true;
}

bool vrx_schedule_graph(vrx_schedule_t *s, const vrx_recording_t *r, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	vrx_logical_t *logical = vrx_logical_build(r->graph);
	if (!logical)
		return false;
	vrx_graph_t *graph = NULL;
	if (inputs(r) && check_groups(s, logical, r, snapshot))
		graph = vrx_graph_build(logical);
	bool ok = graph && lower(s, logical, graph, r, snapshot);
	if (ok)
		stats->peak_bytes += r->group_count * sizeof(vrx_name_t) + s->pass_count * (sizeof(vrx_pass_t) + sizeof(vrx_phase_desc_t));
	vrx_graph_free(graph);
	vrx_logical_free(logical);
	return ok;
}
