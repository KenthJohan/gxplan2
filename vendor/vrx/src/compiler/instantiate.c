#include "execution.h"
#include "../recording/graph.h"
#include "../resources/geometry.h"
#include "../resources/versions.h"

/* Every actual extent is a restriction of the declared one. A replacement
 * inherits both the length and the backing of its predecessor. Fixed reads
 * and writes must survive restriction intact, including in dead branches. */
static bool binding(const vrx_execution_plan_t *p, const vrx_joined_t *s, uint32_t i)
{
	const vrx_version_t *v = p->desc.versions + i, *actual = s->desc.versions + i;
	vrx_region_t         bound = v->extent, range = actual->extent;
	vrx_origin_t         origin = actual->origin == VRX_HOST_WRITE ? VRX_IMPORTED_INITIALIZED : actual->origin;
	if (origin != v->origin || range.kind != bound.kind || !vrx_region_valid(range))
		return vrx_logical_fail("incompatible plan binding or initialization", NULL, v->id, NULL, 0);
	if (bound.kind == VRX_TEXTURE_RANGE) {
		bound.texture.texture = range.texture.texture;
		if (!vrx_region_resolve(bound, &range) || !vrx_region_resolve(range, &bound))
			return vrx_logical_fail("incompatible image subresources", NULL, v->id, NULL, 0);
	} else {
		vrx_plan_buffer_t rule   = p->rules[i];
		vrx_layout_t      layout = rule.layout, supplied = s->arrays[i]->array.layout;
		uint32_t          bytes = range.buffer.byte_size;
		if (bytes > bound.buffer.byte_size || (!rule.length_parameter && bytes != bound.buffer.byte_size))
			return vrx_logical_fail("invalid active plan length", NULL, v->id, NULL, 0);
		if (layout.stride && (layout.id != supplied.id || layout.stride != supplied.stride || layout.alignment != supplied.alignment ||
		                      range.buffer.byte_offset % layout.alignment || bytes % layout.stride))
			return vrx_logical_fail("incompatible plan buffer layout", NULL, v->id, NULL, 0);
	}
	return true;
}

/* Within one slot all versions share a single translation. Across slots
 * disjoint reservations may share the same physical frame partition. */
static bool sharing(const vrx_execution_plan_t *p, const vrx_joined_t *s, uint32_t i)
{
	const vrx_version_t *v      = p->desc.versions + i;
	vrx_region_t         a      = s->desc.versions[i].extent;
	uint32_t             length = p->rules[i].length_parameter;
	for (uint32_t j = 0; j < i; ++j) {
		const vrx_version_t *u = p->desc.versions + j;
		vrx_region_t         b = s->desc.versions[j].extent;
		if (length && length == p->rules[j].length_parameter && a.buffer.byte_size != b.buffer.byte_size)
			return vrx_logical_fail("conflicting active plan lengths", NULL, v->id, NULL, u->id);
		if (v->slot == u->slot) {
			if (vrx_region_backing(a) != vrx_region_backing(b) ||
			    (a.kind == VRX_BUFFER_RANGE && (int64_t)a.buffer.byte_offset - v->extent.buffer.byte_offset !=
			                                   (int64_t)b.buffer.byte_offset - u->extent.buffer.byte_offset))
				return vrx_logical_fail("incompatible plan storage slot", NULL, v->id, NULL, u->id);
		} else if (vrx_regions_overlap(a, b))
			return vrx_logical_fail("undeclared plan alias", NULL, v->id, NULL, u->id);
	}
	return true;
}

/* Resolve a declaration in allocation coordinates. Only whole operands
 * follow a length parameter. Check before adding the physical offset. */
static bool operand(const vrx_execution_plan_t *p, const vrx_joined_t *s, const vrx_work_t *w, vrx_access_t *a)
{
	uint32_t     i      = vrx_version_index(p->logical, a->version);
	vrx_region_t extent = s->desc.versions[i].extent;
	if (a->range.kind == VRX_BUFFER_RANGE) {
		uint32_t relative = a->range.buffer.byte_offset - p->desc.versions[i].extent.buffer.byte_offset;
		if (relative >= extent.buffer.byte_size)
			return vrx_logical_fail("plan operand outside active range", w, a->version, NULL, 0);
		a->range.buffer.byte_offset = extent.buffer.byte_offset + relative;
	}
	return vrx_region_resolve(extent, &a->range) ||
	       vrx_logical_fail("plan operand outside active range", w, a->version, NULL, 0);
}

static bool permitted(const vrx_work_t *w, vrx_version_id_t id, vrx_access_role_t role, vrx_region_t range)
{
	for (uint32_t i = 0; i < w->access_count; ++i) {
		const vrx_access_t *a = w->accesses + i;
		if (a->version == id && a->role == role && vrx_region_resolve(a->range, &range))
			return true;
	}
	return vrx_logical_fail("undeclared plan draw read", w, id, NULL, 0);
}

static bool render(const vrx_work_t *w, const vrx_render_input_t *list)
{
	for (const vrx_draw_input_t *in = list->first; in; in = in->next) {
		const vrx_packet_t *packet = in->packet;
		if ((packet->flags & VRX_SIDE_EFFECT) && (list->group.draw_count != 1 || !w->observable))
			return vrx_logical_fail("side effect needs an observable group of one", w, in->mesh.vertices, NULL, 0);
		const vrx_geometry_t *g = vrx_packet_geometry(packet);
		if (!permitted(w, in->mesh.vertices, VRX_ACCESS_VERTEX, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = g->vertices}))
			return false;
		if (packet->tag == VRX_INDEXED) {
			const vrx_indexed_packet_t *draw    = vrx_payload(packet);
			vrx_buffer_slice_t          records = {in->instance_buffer, draw->instance_offset, draw->instance_bytes};
			if (!permitted(w, in->mesh.indices, VRX_ACCESS_INDEX, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = g->indices}) ||
			    !permitted(w, in->instances, VRX_ACCESS_STORAGE, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = records}))
				return false;
		}
		for (uint32_t j = 0; j < in->sample_count; ++j)
			if (!permitted(w, in->samples[j], VRX_ACCESS_SAMPLED, (vrx_region_t){.kind = VRX_TEXTURE_RANGE, .texture = in->material.views[j]}))
				return false;
	}
	return true;
}

bool vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	const vrx_execution_plan_t *p = r->plan.plan;
	const vrx_joined_t         *s = r->joined;
	for (uint32_t i = 0; i < p->desc.version_count; ++i)
		if (!binding(p, s, i) || !sharing(p, s, i))
			return false;

	/* Only one group's operand bounds are needed at a time. Never expand
	 * the draw list into the dependency builder or modify the plan. */
	vrx_access_t *uses = s->operands;
	for (uint32_t i = 0; i < p->desc.work_count; ++i) {
		vrx_work_group_t group = p->logical->groups[i];
		vrx_work_t       w     = *group.work;
		for (uint32_t j = 0; j < w.access_count; ++j) {
			uses[j] = w.accesses[j];
			if (!operand(p, s, &w, uses + j))
				return false;
			vrx_access_t a = uses[j];
			if (a.role == VRX_ACCESS_VERTEX || a.role == VRX_ACCESS_INDEX) {
				uint32_t           index = vrx_version_index(p->logical, a.version);
				vrx_buffer_usage_t usage = a.role == VRX_ACCESS_VERTEX ? VRX_BUFFER_VERTEX : VRX_BUFFER_INDEX;
				if (!vrx_registry_binding(snapshot, a.range.buffer, p->rules[index].layout.stride, usage))
					return vrx_logical_fail("invalid plan geometry binding", &w, a.version, NULL, 0);
			}
		}
		w.accesses = uses;
		if (w.render) {
			if (!render(&w, s->renders + i))
				return false;
			continue;
		}
		if (w.kind == VRX_WORK_COPY && uses[0].intent != VRX_READ) {
			vrx_access_t tmp = uses[0];
			uses[0]          = uses[1];
			uses[1]          = tmp;
		}
		vrx_dispatch_t dispatch;
		if (w.kind == VRX_WORK_COMPUTE) {
			dispatch   = s->devices[i].dispatch.command;
			w.dispatch = &dispatch;
		}
		group.work     = &w;
		group.accesses = uses;
		if (!vrx_check_device_group(r, snapshot, &group, i))
			return false;
	}
	return true;
}
