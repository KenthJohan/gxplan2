#include "execution.h"
#include <string.h>
#include "../recording/declarations.h"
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

static bool sharing(const vrx_execution_plan_t *p, const vrx_joined_t *s, uint32_t i)
{
	const vrx_version_t *v = p->desc.versions + i;
	vrx_binding_class_t  c = p->classes[i];
	vrx_region_t         a = s->desc.versions[i].extent;
	if (c.length != i && a.buffer.byte_size != s->desc.versions[c.length].extent.buffer.byte_size)
		return vrx_logical_fail("conflicting active plan lengths", NULL, v->id, NULL, p->desc.versions[c.length].id);
	if (c.slot != i) {
		const vrx_version_t *u = p->desc.versions + c.slot;
		vrx_region_t         b = s->desc.versions[c.slot].extent;
		if (vrx_region_backing(a) != vrx_region_backing(b) ||
		    (a.kind == VRX_BUFFER_RANGE && (int64_t)a.buffer.byte_offset - v->extent.buffer.byte_offset !=
		                                   (int64_t)b.buffer.byte_offset - u->extent.buffer.byte_offset))
			return vrx_logical_fail("incompatible plan storage slot", NULL, v->id, NULL, u->id);
	}
	return true;
}

static bool before(vrx_region_t a, vrx_region_t b)
{
	if (a.kind != b.kind)
		return a.kind < b.kind;
	if (vrx_region_backing(a) != vrx_region_backing(b))
		return vrx_region_backing(a) < vrx_region_backing(b);
	return a.kind == VRX_TEXTURE_RANGE || a.buffer.byte_offset <= b.buffer.byte_offset;
}

/* In-place caller scratch avoids libc sort allocations at frame time.
 * Already ordered runs need only a boundary comparison. */
static void order_ranges(const vrx_version_t *v, uint32_t *order, uint32_t *temp, size_t n)
{
	if (n < 2)
		return;
	size_t m = n / 2;
	order_ranges(v, order, temp, m);
	order_ranges(v, order + m, temp, n - m);
	if (before(v[order[m - 1]].extent, v[order[m]].extent))
		return;
	size_t left = 0, right = m;
	for (size_t j = 0; j < n; ++j)
		temp[j] = right == n || (left < m && before(v[order[left]].extent, v[order[right]].extent)) ? order[left++] : order[right++];
	memcpy(order, temp, n * sizeof(*order));
}

static bool aliases(const vrx_execution_plan_t *p, const vrx_joined_t *s)
{
	const vrx_version_t *v = s->desc.versions, *decl = p->desc.versions;
	uint32_t             n = p->desc.version_count, *order = (void *)s->operands;
	for (uint32_t i = 0; i < n; ++i)
		order[i] = i;
	order_ranges(v, order, order + n, n);
	/* In a valid prefix, all buffers still active at the next start
	 * share a slot. Keep the longest one through nested shorter reads.
	 * Images have several axes, so test all views of this image. */
	uint32_t first = 0, longest = 0;
	for (uint32_t k = 0; k < n; ++k) {
		uint32_t     i = order[k];
		vrx_region_t a = v[i].extent, b = v[longest].extent;
		if (!k || a.kind != b.kind || vrx_region_backing(a) != vrx_region_backing(b)) {
			first   = k;
			longest = i;
		} else if (a.kind == VRX_BUFFER_RANGE) {
			uint32_t end = b.buffer.byte_offset + b.buffer.byte_size;
			if (a.buffer.byte_offset < end && decl[i].slot != decl[longest].slot)
				return vrx_logical_fail("undeclared plan alias", NULL, v[i].id, NULL, v[longest].id);
			if (a.buffer.byte_offset + a.buffer.byte_size > end)
				longest = i;
		} else {
			for (uint32_t j = first; j < k; ++j)
				if (decl[i].slot != decl[order[j]].slot && vrx_regions_overlap(a, v[order[j]].extent))
					return vrx_logical_fail("undeclared plan alias", NULL, v[i].id, NULL, v[order[j]].id);
		}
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

static bool permitted(const vrx_read_index_t *index, const vrx_access_t *declared, const vrx_work_t *w, vrx_version_id_t id, vrx_access_role_t role, vrx_region_t range)
{
	size_t bucket = vrx_read_bucket(index, id, role);
	for (uint32_t link = w->access_count ? index->heads[bucket] : 0; link; link = index->next[link - 1]) {
		const vrx_access_t *a = w->accesses + link - 1;
		if (a->version != id || a->role != role)
			continue;
		/* The join selected buffers within this exact named reservation.
		 * Material views are independently supplied by the device. */
		if ((role != VRX_ACCESS_SAMPLED && declared[link - 1].range.kind == VRX_WHOLE_VERSION) || vrx_region_resolve(a->range, &range))
			return true;
	}
	return vrx_logical_fail("undeclared plan draw read", w, id, NULL, 0);
}

static bool render(const vrx_read_index_t *index, const vrx_access_t *declared, const vrx_work_t *w, const vrx_render_input_t *list)
{
	for (const vrx_draw_input_t *in = list->first; in; in = in->next) {
		const vrx_packet_t *packet = in->packet;
		if ((packet->flags & VRX_SIDE_EFFECT) && (list->group.draw_count != 1 || !w->observable))
			return vrx_logical_fail("side effect needs an observable group of one", w, in->mesh.vertices, NULL, 0);
		const vrx_geometry_t *g = vrx_packet_geometry(packet);
		if (!permitted(index, declared, w, in->mesh.vertices, VRX_ACCESS_VERTEX, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = g->vertices}))
			return false;
		if (packet->tag == VRX_INDEXED) {
			const vrx_indexed_packet_t *draw    = vrx_payload(packet);
			vrx_buffer_slice_t          records = {in->instance_buffer, draw->instance_offset, draw->instance_bytes};
			if (packet->flags & VRX_PACKET_GENERATED) {
				const vrx_argument_input_t *arg = vrx_argument_input(packet);
				if (!permitted(index, declared, w, arg->version, VRX_ACCESS_INDIRECT, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = arg->arguments}))
					return false;
				uint32_t i = 0;
				while (i < w->access_count && !(w->accesses[i].intent == VRX_READ_PREFIX && w->accesses[i].count == arg->version))
					++i;
				if (i == w->access_count)
					return vrx_logical_fail("missing guarded index read", w, arg->version, NULL, 0);
			}
			if (!permitted(index, declared, w, in->mesh.indices, VRX_ACCESS_INDEX, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = g->indices}) ||
			    !permitted(index, declared, w, in->instances, VRX_ACCESS_STORAGE, (vrx_region_t){.kind = VRX_BUFFER_RANGE, .buffer = records}))
				return false;
		}
		for (uint32_t j = 0; j < in->sample_count; ++j)
			if (!permitted(index, declared, w, in->samples[j], VRX_ACCESS_SAMPLED, (vrx_region_t){.kind = VRX_TEXTURE_RANGE, .texture = in->material.views[j]}))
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

	if (!aliases(p, s))
		return false;

	/* Only one group's operand bounds are needed at a time. Never expand
	 * the draw list into the dependency builder or modify the plan. */
	vrx_access_t *uses = s->operands;
	for (uint32_t i = 0; i < p->desc.work_count; ++i) {
		vrx_work_group_t    group    = p->logical->groups[i];
		vrx_work_t          w        = *group.work;
		const vrx_access_t *declared = w.accesses;
		if (w.prefix)
			w.access_count = group.access_count;
		for (uint32_t j = 0; j < w.access_count; ++j) {
			/* The three derived writes always cover whole fixed versions. */
			if (j < group.work->access_count)
				uses[j] = declared[j];
			else {
				uses[j]       = group.accesses[j];
				uses[j].range = (vrx_region_t){0};
			}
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
		if (w.kind == VRX_WORK_RENDER) {
			if (!render(p->reads + i, group.work->accesses, &w, &s->payloads[i].render))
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
			dispatch   = s->payloads[i].dispatch.command;
			w.dispatch = &dispatch;
		}
		group.work     = &w;
		group.accesses = uses;
		if (!vrx_check_device_group(r, snapshot, &group, i))
			return false;
	}
	return true;
}
