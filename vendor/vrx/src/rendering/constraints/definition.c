#include "internal.h"
#include "../resources/geometry.h"
#include "../resources/registry.h"
#include <stdlib.h>

/* Declared bounds have already been resolved. Keep the distinction between
 * a fixed subrange and a whole operand following its active byte length. */
static bool buffers(const vrx_graph_definition_t *d, const vrx_logical_t *l, vrx_plan_buffer_t *rules)
{
	for (uint32_t i = 0; i < d->buffer_count; ++i) {
		vrx_plan_buffer_t rule = d->buffers[i];
		uint32_t          n    = vrx_version_index(l, rule.version);
		if (n == UINT32_MAX || rules[n].version || d->versions[n].extent.kind != VRX_BUFFER_RANGE)
			return vrx_logical_fail("invalid buffer contract", NULL, rule.version, NULL, 0);
		vrx_buffer_slice_t b = d->versions[n].extent.buffer;
		vrx_layout_t       a = rule.layout;
		if ((a.id || a.stride || a.alignment) &&
		    (!a.stride || !vrx_alignment_valid(a.alignment) || b.byte_offset % a.alignment ||
		     b.byte_size % a.stride || (a.id && !vrx_pipeline_layout(a))))
			return vrx_logical_fail("invalid buffer layout", NULL, rule.version, NULL, 0);
		rules[n] = rule;
	}
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = d->versions + i;
		if (!v->previous)
			continue;
		vrx_plan_buffer_t a = rules[i], b = rules[vrx_version_index(l, v->previous)];
		if (a.length_parameter != b.length_parameter || a.layout.id != b.layout.id ||
		    a.layout.stride != b.layout.stride || a.layout.alignment != b.layout.alignment)
			return vrx_logical_fail("incompatible replacement", NULL, v->id, NULL, v->previous);
	}
	return true;
}

static vrx_transient_use_t *owned(vrx_transient_use_t *uses, uint32_t count, uint32_t slot)
{
	for (uint32_t i = 0; i < count; i++)
		if (uses[i].storage.slot == slot)
			return uses + i;
	return NULL;
}

static bool storage_rules(const vrx_graph_definition_t *d, const vrx_logical_t *l, const vrx_plan_buffer_t *rules, vrx_transient_use_t *uses)
{
	for (uint32_t i = 0; i < d->transient_count; i++) {
		vrx_transient_t t = d->transients[i];
		if (!t.slot || owned(uses, i, t.slot) || !!t.width != !!t.height || (!t.width && t.bgra) ||
		    (uint64_t)t.width * t.height > UINT64_MAX / (4u * VRX_TRANSIENT_LIMIT * VRX_FRAMES_IN_FLIGHT))
			return vrx_logical_fail("invalid transient descriptor", NULL, 0, NULL, 0);
		uses[i].storage = t;
		bool found      = false;
		for (uint32_t j = 0; j < d->version_count; j++) {
			const vrx_version_t *v = d->versions + j;
			if (v->slot != t.slot)
				continue;
			if (v->origin != VRX_PRODUCED || (v->extent.kind == VRX_TEXTURE_RANGE) != !!t.width)
				return vrx_logical_fail("transient must be produced with matching kind", NULL, v->id, NULL, 0);
			if (!t.width) {
				vrx_buffer_slice_t b = v->extent.buffer;
				if (b.byte_offset || b.byte_size % 4 || (found && (uses[i].bytes != b.byte_size || uses[i].length_parameter != rules[j].length_parameter)))
					return vrx_logical_fail("incompatible transient extent", NULL, v->id, NULL, 0);
				uses[i].bytes            = b.byte_size;
				uses[i].length_parameter = rules[j].length_parameter;
			} else {
				vrx_texture_view_t view = v->extent.texture;
				if (view.first_mip || view.first_layer || view.mip_count != 1 || view.layer_count != 1 || view.aspects != VRX_ASPECT_COLOR)
					return vrx_logical_fail("invalid transient color view", NULL, v->id, NULL, 0);
			}
			found = true;
		}
		if (!found)
			return vrx_logical_fail("unknown transient slot", NULL, 0, NULL, 0);
	}
	for (uint32_t i = 0; i < d->work_count; i++) {
		const vrx_work_group_t *g = l->groups + i;
		for (size_t j = 0; j < g->access_count; j++) {
			const vrx_access_t  *a = g->accesses + j;
			const vrx_version_t *v = d->versions + vrx_version_index(l, a->version);
			vrx_transient_use_t *u = owned(uses, d->transient_count, v->slot);
			if (!u)
				continue;
			if (a->role == VRX_ACCESS_VERTEX)
				u->usage |= VRX_BUFFER_VERTEX;
			else if (a->role == VRX_ACCESS_INDEX)
				u->usage |= VRX_BUFFER_INDEX;
			else if (a->role == VRX_ACCESS_STORAGE && a->stage == VRX_STAGE_COMPUTE)
				u->usage |= VRX_BUFFER_COMPUTE;
			else if (a->role == VRX_ACCESS_INDIRECT)
				u->usage |= VRX_BUFFER_INDIRECT;
			else if (a->intent == VRX_READ_PREFIX)
				u->usage |= VRX_BUFFER_STORAGE;
			else if (a->role != VRX_ACCESS_TRANSFER && a->role != VRX_ACCESS_ATTACHMENT)
				return vrx_logical_fail("unsupported transient role", g->work, v->id, NULL, 0);
			if (((u->usage & VRX_BUFFER_VERTEX) && (u->usage & VRX_BUFFER_INDEX)) || ((u->usage & VRX_BUFFER_STORAGE) && (u->usage & (VRX_BUFFER_VERTEX | VRX_BUFFER_INDEX))))
				return vrx_logical_fail("incompatible transient graphics usages", g->work, v->id, NULL, 0);
		}
	}
	/* SDL requires a native usage even for a transfer-only buffer. */
	for (uint32_t i = 0; i < d->transient_count; i++)
		if (uses[i].bytes && !uses[i].usage)
			uses[i].usage = VRX_BUFFER_STORAGE;
	return true;
}

static bool color_slot(const vrx_logical_t *l, uint32_t *target, vrx_transient_use_t *uses, uint32_t count)
{
	for (uint32_t i = 0; i < l->desc->work_count; ++i) {
		const vrx_work_t *w = l->desc->work + i;
		if (!w->render)
			continue;
		const vrx_attachment_t *a      = w->render->attachments;
		vrx_version_id_t        ids[]  = {a->output, a->input};
		uint32_t                output = l->desc->versions[vrx_version_index(l, a->output)].slot;
		for (unsigned j = 0; j < 2 && ids[j]; ++j) {
			const vrx_version_t *v = l->desc->versions + vrx_version_index(l, ids[j]);
			vrx_texture_view_t   t = v->extent.texture;
			if (t.first_mip || t.first_layer || t.mip_count != 1 || t.layer_count != 1 ||
			    t.aspects != VRX_ASPECT_COLOR || v->slot != output)
				return vrx_logical_fail("invalid frame color slot", w, v->id, NULL, 0);
			if (!owned(uses, count, v->slot)) {
				if (*target && *target != v->slot)
					return vrx_logical_fail("invalid frame color slot", w, v->id, NULL, 0);
				*target = v->slot;
			}
		}
	}
	return true;
}

static bool draw_input(const vrx_access_t *a, vrx_layout_t layout, const vrx_version_t *v, uint32_t target)
{
	if (a->intent == VRX_READ_PREFIX)
		return a->role == VRX_ACCESS_STORAGE && a->stage == VRX_STAGE_VERTEX;
	if (a->intent != VRX_READ)
		return false;
	if (a->role == VRX_ACCESS_INDIRECT)
		return true;
	if (a->role == VRX_ACCESS_SAMPLED)
		return v->slot != target && a->stage == VRX_STAGE_FRAGMENT;
	vrx_buffer_slice_t b = a->range.buffer;
	switch (a->role) {
	case VRX_ACCESS_INDEX:
		return !layout.id && vrx_index_layout(b, layout.stride);
	case VRX_ACCESS_VERTEX:
		return !layout.id && vrx_vertex_layout(b, layout.stride);
	case VRX_ACCESS_STORAGE:
		return a->stage == VRX_STAGE_VERTEX && layout.id && !(b.byte_size % layout.stride) &&
		       !((b.byte_offset - v->extent.buffer.byte_offset) % layout.stride);
	default:
		return false;
	}
}

static bool device_operation(const vrx_logical_t *l, const vrx_work_group_t *group, const vrx_plan_buffer_t *rules)
{
	const vrx_work_t   *w    = group->work;
	bool                copy = w->kind == VRX_WORK_COPY;
	const vrx_access_t *a    = group->accesses;
	uint32_t            slots[VRX_COMPUTE_BINDINGS], parameters[VRX_COMPUTE_BINDINGS];
	unsigned            reads = 0, bound = 0, prior = 0;
	for (size_t i = 0; i < group->access_count; ++i) {
		const vrx_access_t *use   = a + i;
		uint32_t            index = vrx_version_index(l, use->version);
		uint32_t            slot  = l->desc->versions[index].slot;
		vrx_buffer_slice_t  b     = use->range.buffer;
		if (w->prefix && (i == 0 ? use->intent != VRX_READ : rules[index].length_parameter != 0))
			return vrx_logical_fail("invalid indexed prefix operand", w, use->version, NULL, 0);
		if (use->range.kind != VRX_BUFFER_RANGE || (b.byte_offset | b.byte_size) % 4 ||
		    (!copy && (use->role != VRX_ACCESS_STORAGE || (use->intent != VRX_READ && use->intent != VRX_WRITE && use->intent != VRX_WRITE_PREFIX))))
			return vrx_logical_fail("invalid device operand", w, use->version, NULL, 0);
		/* Copy expansion canonicalizes the read before the write. */
		size_t   original  = copy && w->accesses[0].intent != VRX_READ ? 1 - i : i;
		uint32_t parameter = original < w->access_count && w->accesses[original].range.kind == VRX_WHOLE_VERSION ? rules[index].length_parameter : 0;
		if (copy && i && parameters[0] != parameter)
			return vrx_logical_fail("different copy lengths", w, a->version, NULL, use->version);
		if (!copy && use->intent == VRX_READ && bound > reads) {
			unsigned j = reads;
			while (j < bound && slots[j] != slot)
				++j;
			if (j == bound || (prior & (1u << j)) || parameters[j] != parameter ||
			    b.byte_offset != a[j].range.buffer.byte_offset || b.byte_size != a[j].range.buffer.byte_size)
				return vrx_logical_fail("invalid in-place read", w, use->version, NULL, 0);
			prior |= 1u << j;
			continue;
		}
		if (prior || bound == VRX_COMPUTE_BINDINGS)
			return vrx_logical_fail("invalid binding order or count", w, use->version, NULL, 0);
		if (!copy && use->intent != VRX_READ)
			for (unsigned j = 0; j < bound; ++j)
				if (slots[j] == slot)
					return vrx_logical_fail("shared writable binding", w, use->version, NULL, a[j].version);
		reads += use->intent == VRX_READ;
		parameters[bound] = parameter;
		slots[bound++]    = slot;
	}
	return reads < bound || vrx_logical_fail("missing writable binding", w, 0, NULL, 0);
}

static bool operations(const vrx_logical_t *l, const vrx_plan_buffer_t *rules, vrx_transient_use_t *uses, uint32_t count)
{
	uint32_t target = 0;
	if (!color_slot(l, &target, uses, count))
		return false;
	for (uint32_t i = 0; i < l->desc->work_count; ++i) {
		const vrx_work_group_t *group = l->groups + i;
		const vrx_work_t       *w     = group->work;
		if (group->requirements & ~(w->kind == VRX_WORK_COMPUTE ? VRX_REQUIRE_COMPUTE : w->render ? (VRX_REQUIRE_INDIRECT | VRX_REQUIRE_INDIRECT_COUNT) :
		                                                                                            0))
			return vrx_logical_fail("unsupported requirements", w, 0, NULL, 0);
		if (!w->render) {
			if (w->prefix) {
				uint32_t     n      = vrx_version_index(l, w->prefix->instances);
				vrx_layout_t layout = rules[n].layout;
				if (!layout.id || (uint64_t)w->prefix->capacity * layout.stride > l->desc->versions[n].extent.buffer.byte_size)
					return vrx_logical_fail("invalid indexed candidate range", w, w->prefix->instances, NULL, 0);
			}
			if (!device_operation(l, group, rules))
				return false;
			continue;
		}
		bool counted = false;
		for (uint32_t j = 0; j < w->access_count; ++j) {
			const vrx_access_t *a = group->accesses + j;
			uint32_t            n = vrx_version_index(l, a->version);
			if (a->role == VRX_ACCESS_INDIRECT || a->intent == VRX_READ_PREFIX) {
				uint32_t            k      = a->role == VRX_ACCESS_INDIRECT ? n : vrx_version_index(l, a->count);
				const vrx_prefix_t *prefix = vrx_indexed_prefix(l, k);
				if (!prefix || w->accesses[j].range.kind != VRX_WHOLE_VERSION || (a->intent == VRX_READ_PREFIX && a->version != prefix->records))
					return vrx_logical_fail("invalid indexed prefix read", w, a->version, NULL, 0);
				counted |= a->role == VRX_ACCESS_INDIRECT && prefix->mode == VRX_INDIRECT_COUNTED;
			}
			if (!draw_input(a, rules[n].layout, l->desc->versions + n, target))
				return vrx_logical_fail("invalid draw access", w, a->version, NULL, 0);
		}
		if (!counted && (group->requirements & VRX_REQUIRE_INDIRECT_COUNT))
			return vrx_logical_fail("missing counted run", w, 0, NULL, 0);
	}
	return true;
}

bool vrx_graph_check_definition(const vrx_graph_definition_t *d, const vrx_logical_t *l, vrx_plan_buffer_t *rules, vrx_transient_use_t *uses)
{
	for (uint32_t i = 0; i < d->choice_count; ++i)
		if (!vrx_check_roots(l, d->choices[i].roots, d->choices[i].count))
			return false;
	return buffers(d, l, rules) && (!d->transient_count || storage_rules(d, l, rules, uses)) && operations(l, rules, uses, d->transient_count);
}
