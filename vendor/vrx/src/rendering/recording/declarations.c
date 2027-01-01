#include "declarations.h"
#include "../../core/layout.h"
#include "../resources/transient.h"
#include "../resources/geometry.h"
#include "../resources/versions.h"
#include <stdlib.h>
#include <string.h>

typedef enum { INPUT,
	RENDER,
	COPY,
	DISPATCH,
	PASS,
	EDGE,
	ROOT,
	DECLARATION_KINDS,
	/* Plan-only events never contribute to frame-local declaration sizes. */
	RESIZE = DECLARATION_KINDS } kind_t;
typedef struct event {
	struct event *next;
	kind_t        kind;
	union {
		vrx_input_t          input;
		vrx_transient_t      size;
		vrx_graph_render_t   render;
		vrx_graph_copy_t     copy;
		vrx_graph_dispatch_t dispatch;
		struct {
			vrx_work_id_t  id;
			vrx_dispatch_t command;
		} compute;
		vrx_logical_pass_t pass;
		vrx_edge_t         edge;
		vrx_root_t         root;
	};
} event_t;

typedef struct vrx_graph_log {
	event_t         *first, *last;
	size_t           counts[DECLARATION_KINDS];
	size_t           top, capacity;
	vrx_draw_input_t draws[];
} log_t;

bool vrx_graph_reset(vrx_recording_t *r, vrx_texture_view_t target)
{
	if (target.texture.id && (target.first_mip || target.first_layer || target.mip_count != 1 || target.layer_count != 1 || target.aspects != VRX_ASPECT_COLOR))
		return false;
	/* Selections grow from the front and variable-length metadata from the back. */
	size_t bytes = sizeof(log_t) + (size_t)r->limits.draws * sizeof(vrx_draw_input_t) + 16384;
	if (bytes < r->limits.payload_bytes)
		bytes = r->limits.payload_bytes & ~(size_t)7;
	for (size_t i = 0; i < r->limits.workers; ++i) {
		vrx_worker_t *w = r->workers + i;
		if (!w->log && !(w->log = malloc(bytes)))
			return false;
		*w->log = (log_t){.top = bytes, .capacity = bytes};
	}
	r->target     = target;
	r->pass_count = r->group_count = 0;
	return true;
}

static vrx_worker_t *active(vrx_encoder_t e)
{
	vrx_worker_t *w = e.worker;
	if (!w || !e.generation || !w->owner->graph || e.generation != w->owner->generation ||
	    e.generation != w->owner->ring->generation || !w->owner->ring->mapped_base || w->owner->ring->uploads->state != VRX_RECORDING)
		return vrx_reject("Expired or unavailable VRX graph encoder");
	return w;
}

static vrx_worker_t *declaration(vrx_encoder_t e)
{
	vrx_worker_t *w = active(e);
	if (w && w->owner->plan.plan)
		return vrx_reject("A plan frame cannot change graph declarations");
	return w;
}

static bool space(vrx_worker_t *w, size_t bytes)
{
	if (!w)
		return false;
	if (bytes > w->log->top - sizeof(log_t) - w->count * sizeof(vrx_draw_input_t)) {
		vrx_reject("VRX graph metadata budget exhausted");
		return false;
	}
	return true;
}

static void *claim(log_t *l, size_t bytes)
{
	l->top -= bytes;
	return (uint8_t *)l + l->top;
}

static event_t *append(vrx_worker_t *w, kind_t kind)
{
	log_t   *l = w->log;
	event_t *a = claim(l, sizeof(*a));
	a->next    = NULL;
	a->kind    = kind;
	if (l->last)
		l->last->next = a;
	else
		l->first = a;
	l->last = a;
	if (kind < DECLARATION_KINDS)
		l->counts[kind]++;
	return a;
}

void *vrx_graph_alloc(vrx_encoder_t e, vrx_version_id_t id, const vrx_allocation_t *array)
{
	vrx_worker_t *w = active(e);
	if (!space(w, sizeof(event_t)) || !id)
		return vrx_reject("Invalid graph array name or capacity");
	vrx_gring_slice_t slice;
	if (!vrx_gring_alloc(w->owner->ring, array, &slice))
		return vrx_reject("Invalid or exhausted VRX graph array");
	append(w, INPUT)->input = (vrx_input_t){.id = id, .origin = VRX_HOST_WRITE, .array = *array, .request = slice.request, .owner = slice.instance_owner};
	return slice.cpu_ptr;
}

static bool reject_input(const char *reason, vrx_version_id_t id)
{
	vrx_reject(reason);
	return vrx_logical_fail(reason, NULL, id, NULL, 0);
}

static bool resident(vrx_worker_t *w, vrx_version_id_t id, vrx_buffer_slice_t slice, vrx_origin_t origin, vrx_allocation_t array)
{
	if (!space(w, sizeof(event_t)) || !id || (origin != VRX_PRODUCED && origin != VRX_IMPORTED_INITIALIZED) ||
	    !vrx_registry_pin_resident(w->owner->resources, &slice.buffer, 1))
		return reject_input("invalid resident buffer", id);
	append(w, INPUT)->input = (vrx_input_t){.id = id, .origin = origin, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = slice}, .array = array};
	return true;
}

bool vrx_graph_buffer(vrx_encoder_t e, vrx_version_id_t id, vrx_buffer_slice_t slice, vrx_origin_t origin)
{
	return resident(active(e), id, slice, origin, (vrx_allocation_t){VRX_ALLOC_STORAGE, slice.byte_size, {0, 1, 1}});
}

bool vrx_graph_table(vrx_encoder_t e, vrx_version_id_t id, vrx_buffer_handle_t table, vrx_origin_t origin)
{
	vrx_worker_t              *w = active(e);
	const vrx_table_binding_t *t = w ? vrx_registry_table(w->owner->resources, table, false) : NULL;
	if (!t)
		return reject_input("invalid resident table", id);
	return resident(w, id, (vrx_buffer_slice_t){table, 0, t->layout.stride * t->count}, origin,
	(vrx_allocation_t){VRX_ALLOC_INSTANCE, t->count, t->layout});
}

/* Count and pack with the same page predicate. No dirty list or
 * per-page storage on the recording worker. */
static uint32_t dirty_page(const vrx_table_update_t *u, uint64_t baseline, uint32_t first, bool *dirty)
{
	uint32_t n = u->count - first;
	if (n > u->page)
		n = u->page;
	*dirty = baseline == UINT64_MAX;
	for (uint32_t i = first; i < first + n; ++i) {
		if (u->edited[i] > u->revision)
			return 0;
		*dirty |= u->edited[i] > baseline;
	}
	return n;
}

bool vrx_graph_update_table(vrx_encoder_t e, const vrx_table_update_t *u)
{
	vrx_worker_t *w = declaration(e);
	if (!w || w != w->owner->workers || !u || !u->page || !u->first || !u->output || !u->records || !u->edited ||
	    !u->revision || u->revision == UINT64_MAX || (u->scatter.id && u->page != 1))
		return reject_input("invalid table update", 0);
	vrx_resources_t           *r = w->owner->resources;
	const vrx_table_binding_t *t = vrx_registry_table(r, u->table, false);
	uint64_t                   baseline;
	if (!t || t->count != u->count || !vrx_registry_baseline(r, u->table, &baseline) ||
	    (baseline != UINT64_MAX && baseline >= u->revision))
		return reject_input("busy or stale table update", u->output);
	uint32_t count = 0, runs = 0;
	bool     previous = false;
	for (uint32_t i = 0; i < u->count;) {
		bool     dirty;
		uint32_t n = dirty_page(u, baseline, i, &dirty);
		if (!n)
			return reject_input("future table edit", u->output);
		runs += dirty && !previous;
		count += dirty ? n : 0;
		previous = dirty;
		i += n;
	}
	if (!count)
		return vrx_graph_table(e, u->output, u->table, VRX_IMPORTED_INITIALIZED);
	bool     full   = count == u->count;
	uint32_t stride = t->layout.stride, packed = stride + (u->scatter.id ? 4u : 0u);
	if (packed < stride || (!u->scatter.id && runs - 1 > UINT32_MAX - u->first))
		return reject_input("table update overflow", u->output);
	if (full ? !vrx_graph_table(e, u->output, u->table, VRX_PRODUCED) :
	           (!vrx_graph_table(e, u->prior, u->table, VRX_IMPORTED_INITIALIZED) || !vrx_graph_replace(e, u->output, u->prior)))
		return false;
	uint8_t *dst = vrx_graph_alloc(e, u->staging, &(vrx_allocation_t){VRX_ALLOC_STORAGE, count, {0, packed, 4}});
	if (!dst)
		return false;
	uint32_t start = 0, offset = 0, written = 0;
	for (uint32_t i = 0; i < u->count;) {
		bool     dirty;
		uint32_t n = dirty_page(u, baseline, i, &dirty);
		if (dirty) {
			if (u->scatter.id) {
				memcpy(dst, &i, 4);
				memcpy(dst + 4, (const uint8_t *)u->records + i * stride, stride);
				dst += packed;
			}
			i += n;
			if (i < u->count)
				continue;
		}
		if (!u->scatter.id && i > start) {
			uint32_t bytes = (i - start) * stride;
			memcpy(dst + offset, (const uint8_t *)u->records + start * stride, bytes);
			if (!vrx_graph_copy(e, &(vrx_graph_copy_t){.id = u->first + written, .source = u->staging, .destination = u->output, .read = {offset, bytes}, .write = {start * stride, bytes}, .observable = true}))
				return false;
			offset += bytes;
			++written;
		}
		if (!dirty)
			i += n;
		start = i;
	}
	if (u->scatter.id) {
		if (!vrx_graph_dispatch(e, &(vrx_graph_dispatch_t){.id = u->first, .pipeline = u->scatter, .groups = {(count + 63) / 64, 1, 1}, .reads = {u->staging}, .writes = {u->output}, .prior = {full ? 0 : u->prior}, .observable = true}))
			return false;
		written = 1;
	}
	vrx_registry_update(r, u->table, u->revision, written);
	return true;
}

bool vrx_graph_vertices(vrx_encoder_t e, vrx_version_id_t id, const vrx_vertex_range_t *v)
{
	if (!v || !v->stride || !v->count || v->count > UINT32_MAX / v->stride)
		return reject_input("invalid vertex range", id);
	vrx_buffer_slice_t slice = {v->buffer, v->offset, v->count * v->stride};
	if (!vrx_vertex_layout(slice, v->stride))
		return reject_input("invalid vertex layout", id);
	return resident(active(e), id, slice, v->origin, (vrx_allocation_t){VRX_ALLOC_VERTEX, v->count, {0, v->stride, 4}});
}

bool vrx_graph_indices(vrx_encoder_t e, vrx_version_id_t id, vrx_buffer_slice_t slice, vrx_index_format_t format, vrx_origin_t origin)
{
	if (!vrx_index_layout(slice, format) || slice.byte_size % format)
		return false;
	return resident(active(e), id, slice, origin, (vrx_allocation_t){VRX_ALLOC_INDEX, slice.byte_size / format, {0, format, format}});
}

size_t vrx_graph_capacity(const vrx_recording_t *r)
{
	size_t bytes = r->graph_capacity;
	for (size_t i = 0; i < r->limits.workers; i++)
		if (r->workers[i].log)
			bytes += r->workers[i].log->capacity;
	return bytes;
}

bool vrx_graph_mesh(vrx_encoder_t e, vrx_mesh_t ids, const vrx_geometry_t *g)
{
	vrx_worker_t *w = active(e);
	if (!space(w, 2 * sizeof(event_t)) || !ids.vertices || !ids.indices || !g || !vrx_geometry_layout(g, true))
		return reject_input("invalid mesh or exhausted graph budget", ids.vertices);
	if (!vrx_registry_pin_resident(w->owner->resources, (vrx_buffer_handle_t[]){g->vertices.buffer, g->indices.buffer}, 2))
		return reject_input("invalid mesh handle", ids.vertices);
	append(w, INPUT)->input = (vrx_input_t){.id = ids.vertices, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = g->vertices}, .array = {VRX_ALLOC_VERTEX, g->vertices.byte_size / g->vertex_stride, {0, g->vertex_stride, 4}}};
	append(w, INPUT)->input = (vrx_input_t){.id = ids.indices, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = g->indices}, .array = {VRX_ALLOC_INDEX, g->count, {0, g->index_format, g->index_format}}};
	return true;
}

bool vrx_graph_texture(vrx_encoder_t e, vrx_version_id_t id, vrx_texture_view_t view)
{
	vrx_worker_t *w = active(e);
	if (!space(w, sizeof(event_t)) || !id || !view.texture.id)
		return false;
	append(w, INPUT)->input = (vrx_input_t){.id = id, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = view}};
	return true;
}

bool vrx_graph_replace(vrx_encoder_t e, vrx_version_id_t id, vrx_version_id_t previous)
{
	vrx_worker_t *w = declaration(e);
	if (!space(w, sizeof(event_t)) || !id || !previous)
		return false;
	append(w, INPUT)->input = (vrx_input_t){.id = id, .previous = previous};
	return true;
}

bool vrx_graph_render(vrx_encoder_t e, const vrx_graph_render_t *render)
{
	vrx_worker_t *w = declaration(e);
	if (!space(w, sizeof(event_t)) || !render || !render->id || !render->color.output || !w->owner->target.texture.id)
		return false;
	append(w, RENDER)->render = *render;
	return true;
}

bool vrx_graph_copy(vrx_encoder_t e, const vrx_graph_copy_t *copy)
{
	vrx_worker_t *w = declaration(e);
	if (!space(w, sizeof(event_t)) || !copy || !copy->id)
		return false;
	append(w, COPY)->copy = *copy;
	return true;
}

bool vrx_graph_dispatch(vrx_encoder_t e, const vrx_graph_dispatch_t *dispatch)
{
	vrx_worker_t *w = declaration(e);
	if (!space(w, sizeof(event_t)) || !dispatch || !dispatch->id)
		return false;
	append(w, DISPATCH)->dispatch = *dispatch;
	return true;
}

bool vrx_graph_root(vrx_encoder_t e, vrx_root_kind_t kind, vrx_version_id_t id)
{
	vrx_worker_t *w = declaration(e);
	if (!space(w, sizeof(event_t)) || !id)
		return false;
	append(w, ROOT)->root = (vrx_root_t){kind, id};
	return true;
}

bool vrx_graph_edge(vrx_encoder_t e, vrx_work_id_t before, vrx_work_id_t after)
{
	vrx_worker_t *w = declaration(e);
	if (!space(w, sizeof(event_t)) || !before || !after)
		return false;
	append(w, EDGE)->edge = (vrx_edge_t){before, after};
	return true;
}

bool vrx_graph_pass(vrx_encoder_t e, vrx_logical_pass_t pass)
{
	vrx_worker_t *w = declaration(e);
	if (!w || !pass.phases || !pass.phase_count || pass.phase_count > 65536)
		return false;
	size_t   bytes = pass.phase_count * sizeof(*pass.phases);
	uint32_t n     = 0;
	for (unsigned i = 0; i < pass.phase_count; i++) {
		const vrx_logical_phase_t *p = pass.phases + i;
		if (!p->groups || !p->group_count || p->group_count > 65536 - n)
			return false;
		n += p->group_count;
	}
	size_t ids = ((n + 1u) & ~1u) * sizeof(vrx_work_id_t);
	if (!space(w, sizeof(event_t) + bytes + ids))
		return false;
	vrx_logical_phase_t *phases = claim(w->log, bytes);
	vrx_work_id_t       *groups = claim(w->log, ids);
	for (unsigned i = 0; i < pass.phase_count; i++) {
		phases[i] = pass.phases[i];
		memcpy(groups, phases[i].groups, phases[i].group_count * sizeof(*groups));
		phases[i].groups = groups;
		groups += phases[i].group_count;
	}
	pass.phases           = phases;
	append(w, PASS)->pass = pass;
	return true;
}

bool vrx_plan_resize(vrx_encoder_t e, uint32_t slot, uint32_t width, uint32_t height)
{
	vrx_worker_t *w = active(e);
	if (!space(w, sizeof(event_t)) || !w->owner->plan.plan || !slot || !width)
		return reject_input("invalid transient resize", 0);
	append(w, RESIZE)->size = (vrx_transient_t){.slot = slot, .width = width, .height = height};
	return true;
}

vrx_output_t vrx_plan_output(vrx_encoder_t e, uint32_t slot)
{
	vrx_worker_t *w = active(e);
	if (!w || !w->owner->plan.plan || !slot)
		return (vrx_output_t){0};
	return (vrx_output_t){w->owner->resources, e.generation, slot};
}

bool vrx_plan_dispatch(vrx_encoder_t e, vrx_work_id_t id, vrx_dispatch_t dispatch)
{
	vrx_worker_t *w = active(e);
	if (!space(w, sizeof(event_t)) || !w->owner->plan.plan || !id || !dispatch.pipeline.id) {
		vrx_reject("Invalid plan dispatch or exhausted graph budget");
		return false;
	}
	event_t *a         = append(w, DISPATCH);
	a->compute.id      = id;
	a->compute.command = dispatch;
	return true;
}

static vrx_draw_input_t *draw(vrx_encoder_t e, vrx_packet_type_t tag, const vrx_graph_bindings_t *b, const vrx_graph_color_t *c, vrx_work_id_t work, bool indirect)
{
	vrx_worker_t *w = active(e);
	if (!w)
		return NULL;
	vrx_recording_t *r = w->owner;
	size_t           n = tag == VRX_INDEXED ? sizeof(vrx_indexed_packet_t) : sizeof(vrx_gcmd_array_t);
	if (indirect)
		n += sizeof(vrx_argument_input_t);
	size_t bytes = (size_t)b->sample_count * sizeof(*b->samples);
	if (!work || (b->flags & ~(VRX_SIDE_EFFECT | VRX_BOUNDARY_BEFORE)) || (bytes && !b->samples) ||
	    w->count == r->limits.draws || n > r->limits.payload_bytes - (w->bytes - w->count * sizeof(vrx_packet_t)) ||
	    !space(w, sizeof(vrx_draw_input_t) + bytes + (c->output ? sizeof(event_t) : 0)))
		return vrx_reject("Invalid graph draw or encoder budget exhausted");
	unsigned        pipeline = b->slots.pipeline, material = b->slots.material;
	vrx_bindings_t *m = r->bindings;
	if (m) {
		if (pipeline || material || !b->pipeline.id || !b->material.id ||
		    m->pipelines.live[pipeline = vrx_binding_slot(b->pipeline.id)] != b->pipeline.id ||
		    m->materials.live[material = vrx_binding_slot(b->material.id)] != b->material.id)
			return vrx_reject("Invalid VRX pipeline or material handle");
	} else if (b->pipeline.id || b->material.id || pipeline > UINT16_MAX || material > UINT16_MAX)
		return vrx_reject("Invalid low-level graph binding");
	if (c->output) {
		if (!vrx_graph_render(e, &(vrx_graph_render_t){.id = work, .color = *c, .observable = !!(b->flags & VRX_SIDE_EFFECT)}))
			return vrx_reject("Invalid graph color action");
	} else if (c->input || c->load || c->store || c->clear[0] || c->clear[1] || c->clear[2] || c->clear[3])
		return vrx_reject("Missing graph color output");
	if (m) {
		vrx_pool_pin(&m->pipelines, pipeline);
		vrx_pool_pin(&m->materials, material);
	}
	vrx_packet_t *p         = (void *)(w->arena + w->bytes);
	*p                      = (vrx_packet_t){b->sequence, b->depth, 0, pipeline, material, tag, b->flags};
	vrx_draw_input_t *input = w->log->draws + w->count++;
	input->work             = work;
	input->packet           = p;
	input->vertex_stride    = b->vertex_stride;
	input->sample_count     = b->sample_count;
	input->samples          = bytes ? memcpy(claim(w->log, bytes), b->samples, bytes) : NULL;
	w->bytes += sizeof(*p) + n;
	return input;
}

bool vrx_graph_draw_indexed(vrx_encoder_t e, const vrx_graph_indexed_t *d)
{
	vrx_worker_t *worker = e.worker;
	if (!d || (d->argument_offset && (!d->arguments || !worker || worker->owner->plan.plan)) || (d->arguments && (d->flags & VRX_GCMD_INDEXED_BATCHABLE)) || (d->flags & ~(VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE)))
		return false;
	vrx_draw_input_t *in = draw(e, VRX_INDEXED, &d->bindings, &d->color, d->id, d->arguments != 0);
	if (!in)
		return false;
	in->mesh                  = d->mesh;
	in->instances             = d->instances;
	in->vertices              = d->vertex_range;
	in->indices               = d->index_range;
	in->records               = d->instance_range;
	in->generation            = d->generation;
	vrx_indexed_packet_t *out = (void *)(in->packet + 1);
	out->flags                = d->flags;
	if (d->arguments) {
		in->packet->flags |= VRX_PACKET_INDIRECT;
		if (worker->owner->plan.plan)
			in->packet->flags |= VRX_PACKET_GENERATED;
		vrx_argument_input_t *args = (void *)(out + 1);
		*args                      = (vrx_argument_input_t){.version = d->arguments, .offset = d->argument_offset};
	}
	return true;
}

bool vrx_graph_draw_array(vrx_encoder_t e, const vrx_graph_array_t *d)
{
	if (!d)
		return false;
	vrx_draw_input_t *in = draw(e, VRX_ARRAY, &d->bindings, &d->color, d->id, false);
	if (!in)
		return false;
	in->mesh              = (vrx_mesh_t){.vertices = d->vertices};
	in->instances         = 0;
	in->vertices          = d->vertex_range;
	vrx_gcmd_array_t *out = (void *)(in->packet + 1);
	memcpy(out->model_matrix, d->model, sizeof(d->model));
	out->instance_count = d->instance_count ? d->instance_count : 1;
	return true;
}

/* Only the joined coordinator can read names or publish reservations.
 * Layout and owner follow explicit ancestry, never a buffer lookup. */
typedef struct {
	vrx_recording_t     *r;
	const vrx_logical_t *definition;
	vrx_version_t       *versions;
	vrx_work_t          *work;
	vrx_logical_pass_t  *passes;
	vrx_name_t          *values, *groups;
	const vrx_input_t  **arrays;
	vrx_access_t        *access;
	vrx_dispatch_t      *dispatch;
} join_t;

static uint32_t lookup(const join_t *j, vrx_version_id_t id)
{
	if (j->definition)
		return vrx_version_index(j->definition, id);
	return vrx_find_name(j->values, j->r->joined->desc.version_count, id);
}

static bool select_array(const join_t *j, vrx_version_id_t id, vrx_allocation_kind_t kind, vrx_elements_t range,
vrx_buffer_slice_t *slice, const vrx_input_t **result)
{
	uint32_t index = lookup(j, id);
	if (index == UINT32_MAX)
		return false;
	const vrx_input_t *a = j->arrays[index];
	if (!a || a->array.kind != kind || range.first >= a->array.count || range.count > a->array.count - range.first)
		return false;
	*result = a;
	*slice  = a->extent.buffer;
	slice->byte_offset += range.first * a->array.layout.stride;
	slice->byte_size = (range.count ? range.count : a->array.count - range.first) * a->array.layout.stride;
	return true;
}

/* Trace a range to the actual producer mapping. A replacement has a
 * different version, even if its parent used the very same allocation. */
static bool host_source(const join_t *j, vrx_version_id_t id, vrx_buffer_slice_t range, uint32_t *source)
{
	uint32_t k = lookup(j, id);
	if (k == UINT32_MAX)
		return false;
	const vrx_input_t *in = j->arrays[k];
	if (!in || in->id != id || in->origin != VRX_HOST_WRITE || in->array.kind != VRX_ALLOC_STORAGE)
		return false;
	const vrx_upload_request_t *r      = j->r->ring->uploads->requests + in->request;
	uint32_t                    offset = range.byte_offset - r->destination_offset;
	if (offset > r->bytes || range.byte_size > r->bytes - offset)
		return false;
	*source = r->source_offset + offset;
	return true;
}

static bool resolve_argument(const join_t *j, vrx_argument_input_t *input, const vrx_draw_input_t *d)
{
	uint32_t k = lookup(j, input->version);
	if (k == UINT32_MAX || j->versions[k].extent.kind != VRX_BUFFER_RANGE)
		return false;
	vrx_buffer_slice_t b = j->versions[k].extent.buffer;
	if (j->definition) {
		const vrx_prefix_t   *p    = vrx_indexed_prefix(j->definition, k);
		vrx_indexed_packet_t *draw = (void *)(d->packet + 1);
		if (!p || p->instances != d->instances || d->records.first || d->records.count ||
		    p->index_count != draw->geometry.count || p->capacity > draw->instance_count)
			return false;
		d->packet->flags |= p->mode << VRX_PACKET_MODE_SHIFT;
		input->arguments = b;
		input->records   = j->versions[lookup(j, p->records)].extent.buffer;
		if (input->records.byte_size != (uint64_t)p->capacity * p->stride)
			return false;
		draw->instance_count = p->capacity;
		return true;
	}
	if (input->offset > b.byte_size || sizeof(vrx_indexed_arguments_t) > b.byte_size - input->offset)
		return false;
	b.byte_offset += input->offset;
	b.byte_size      = sizeof(vrx_indexed_arguments_t);
	input->arguments = b;
	if (host_source(j, input->version, b, &input->source))
		return true;
	for (uint32_t i = 0; i < j->r->group_count; i++) {
		const vrx_work_t *op = j->work + i;
		if (op->kind != VRX_WORK_COPY || op->accesses[1].version != input->version)
			continue;
		vrx_buffer_slice_t src = op->accesses[0].range.buffer, dst = op->accesses[1].range.buffer;
		uint32_t           delta = b.byte_offset - dst.byte_offset;
		if (delta > dst.byte_size || b.byte_size > dst.byte_size - delta || src.byte_size != dst.byte_size)
			continue;
		src.byte_offset += delta;
		src.byte_size = b.byte_size;
		return host_source(j, op->accesses[0].version, src, &input->source);
	}
	return false;
}

static bool resolve_draw(const join_t *j, vrx_draw_input_t *d, const vrx_device_t *device)
{
	const vrx_work_t *work = j->r->joined->desc.work;
	uint32_t          k    = j->definition ? vrx_work_index(j->definition, d->work) : vrx_find_name(j->groups, j->r->group_count, d->work);
	if (k == UINT32_MAX || work[k].kind != VRX_WORK_RENDER)
		return vrx_logical_fail("missing render group", &(vrx_work_t){.id = d->work}, d->mesh.vertices, NULL, 0);
	const vrx_work_t   *w      = work + k;
	vrx_render_input_t *render = &j->r->joined->payloads[k].render;
	vrx_packet_t       *p      = d->packet;
	p->group                   = k;
	bool               indexed = p->tag == VRX_INDEXED;
	const vrx_input_t *a;
	vrx_geometry_t     g  = {0};
	uint32_t           vi = lookup(j, d->mesh.vertices);
	const vrx_input_t *v  = vi == UINT32_MAX ? NULL : j->arrays[vi];
	if (!v || (v->array.kind != VRX_ALLOC_VERTEX && !(v->array.kind == VRX_ALLOC_STORAGE && v->origin != VRX_HOST_WRITE)))
		return vrx_logical_fail("invalid vertex selection", w, d->mesh.vertices, NULL, 0);
	g.vertices      = v->extent.buffer;
	g.vertex_stride = v->array.layout.stride == 1 ? d->vertex_stride : v->array.layout.stride;
	if (!vrx_vertex_layout(g.vertices, g.vertex_stride) || (v->array.layout.stride != 1 && d->vertex_stride) ||
	    d->vertices.first >= g.vertices.byte_size / g.vertex_stride ||
	    d->vertices.count > g.vertices.byte_size / g.vertex_stride - d->vertices.first)
		return vrx_logical_fail("invalid vertex range or layout", w, d->mesh.vertices, NULL, 0);
	g.vertices.byte_offset += d->vertices.first * g.vertex_stride;
	g.vertices.byte_size = d->vertices.count ? d->vertices.count * g.vertex_stride : g.vertices.byte_size - d->vertices.first * g.vertex_stride;
	vrx_pipeline_inputs_t pipeline;
	if (!device->pipeline(device->context, p->pipeline, &pipeline) || !!pipeline.instances.id != indexed ||
	    !device->material(device->context, p->material, &d->material) || d->material.count != d->sample_count ||
	    (d->sample_count && !d->material.views) ||
	    (pipeline.stride && (pipeline.stride != g.vertex_stride || pipeline.samplers != d->sample_count)))
		return vrx_logical_fail("invalid pipeline layout or material", w, d->mesh.vertices, NULL, d->instances);
	for (uint32_t i = 0; i < d->sample_count; ++i) {
		uint64_t texture = d->material.views[i].texture.id;
		if (!texture || texture == j->r->target.texture.id)
			return vrx_logical_fail("missing sampled texture or sampling frame color", w, d->samples[i], NULL, 0);
	}
	if (indexed) {
		if (!select_array(j, d->mesh.indices, VRX_ALLOC_INDEX, d->indices, &g.indices, &a))
			return vrx_logical_fail("invalid index selection", w, d->mesh.indices, NULL, 0);
		g.index_format = a->array.layout.stride;
		g.count        = g.indices.byte_size / a->array.layout.stride;
		vrx_buffer_slice_t selected;
		if (!select_array(j, d->instances, VRX_ALLOC_INSTANCE, d->records, &selected, &a) ||
		    a->array.layout.id != pipeline.instances.id || a->array.layout.stride != pipeline.instances.stride || a->array.layout.alignment != pipeline.instances.alignment)
			return vrx_logical_fail("invalid instance selection or pipeline layout", w, d->instances, NULL, 0);
		vrx_indexed_packet_t *draw = (void *)(p + 1);
		d->instance_buffer         = selected.buffer;
		draw->geometry             = g;
		draw->instance_count       = selected.byte_size / a->array.layout.stride;
		draw->instance_offset      = selected.byte_offset;
		draw->instance_bytes       = selected.byte_size;
		if (a->owner & VRX_RESIDENT_OWNER) {
			const vrx_table_binding_t *t = &j->r->ring->uploads->tables[a->owner - VRX_RESIDENT_OWNER];
			for (uint32_t n = 0; n < draw->instance_count; n++)
				if (!d->generation || t->generations[d->records.first + n] != d->generation)
					return vrx_logical_fail("stale table occupant", w, d->instances, NULL, 0);
		} else if (d->generation)
			return vrx_logical_fail("unexpected frame occupant", w, d->instances, NULL, 0);
		draw->instance_owner = a->owner;
	} else {
		g.count                                 = g.vertices.byte_size / g.vertex_stride;
		((vrx_gcmd_array_t *)(p + 1))->geometry = g;
	}
	if (p->flags & VRX_PACKET_INDIRECT) {
		vrx_argument_input_t *input = (void *)((vrx_indexed_packet_t *)(p + 1) + 1);
		if (!resolve_argument(j, input, d))
			return vrx_logical_fail("unproven indirect argument", w, input->version, NULL, 0);
		++render->reads;
	}
	if (render->last)
		render->last->next = d;
	else
		render->first = d;
	d->next      = NULL;
	render->last = d;
	render->reads += (indexed ? 3ull : 1ull) + d->sample_count;
	++render->group.draw_count;
	return true;
}

static bool access(join_t *j, vrx_work_t *w, vrx_version_id_t id, vrx_bytes_t bytes, vrx_intent_t intent)
{
	uint32_t i = lookup(j, id);
	if (i == UINT32_MAX || j->versions[i].extent.kind != VRX_BUFFER_RANGE)
		return vrx_logical_fail("invalid buffer operand", w, id, NULL, 0);
	vrx_region_t        range = j->versions[i].extent;
	vrx_buffer_slice_t *s     = &range.buffer;
	if (bytes.offset >= s->byte_size || bytes.size > s->byte_size - bytes.offset)
		return vrx_logical_fail("invalid buffer range", w, id, NULL, 0);
	s->byte_offset += bytes.offset;
	s->byte_size = bytes.size ? bytes.size : s->byte_size - bytes.offset;
	bool copy    = w->kind == VRX_WORK_COPY;
	*j->access++ = (vrx_access_t){.version = id, .stage = copy ? VRX_STAGE_TRANSFER : VRX_STAGE_COMPUTE, .role = copy ? VRX_ACCESS_TRANSFER : VRX_ACCESS_STORAGE, .intent = intent, .range = range};
	++w->access_count;
	return true;
}

static bool resolve_dispatch(join_t *j, vrx_work_t *w, const vrx_graph_dispatch_t *d)
{
	*j->dispatch = (vrx_dispatch_t){d->pipeline, {d->groups[0], d->groups[1], d->groups[2]}};
	vrx_buffer_slice_t outputs[VRX_COMPUTE_BINDINGS];
	w->dispatch = j->dispatch++;
	w->accesses = j->access;
	for (unsigned set = 0; set < 3; set++) {
		bool ended = false;
		for (unsigned i = 0; i < VRX_COMPUTE_BINDINGS; i++) {
			vrx_version_id_t id    = set == 0 ? d->reads[i] : set == 1 ? d->writes[i] :
			                                                             d->prior[i];
			vrx_bytes_t      range = set ? d->write_ranges[i] : d->read_ranges[i];
			if (set == 2 && !id)
				continue;
			if (!id && !range.offset && !range.size) {
				ended = true;
				continue;
			}
			if (!id || ended || (set == 2 && !d->writes[i]))
				return vrx_logical_fail("invalid storage binding order", w, id, NULL, 0);
			if (!access(j, w, id, range, set == 1 ? VRX_WRITE : VRX_READ))
				return false;
			vrx_buffer_slice_t slice = j->access[-1].range.buffer;
			if (set == 1)
				outputs[i] = slice;
			if (set == 2 && (slice.buffer.id != outputs[i].buffer.id || slice.byte_offset != outputs[i].byte_offset || slice.byte_size != outputs[i].byte_size))
				return vrx_logical_fail("in-place range differs from output", w, id, NULL, d->writes[i]);
		}
	}
	return true;
}

static bool resolve_inputs(join_t *j)
{
	const vrx_logical_desc_t *d = &j->r->joined->desc;
	if (!j->definition) {
		for (uint32_t i = 0; i < d->version_count; i++)
			j->values[i] = (vrx_name_t){j->versions[i].id, i};
		if (!vrx_unique_names(j->values, d->version_count)) {
			for (uint32_t i = 1; i < d->version_count; i++)
				if (j->values[i].id == j->values[i - 1].id)
					return vrx_logical_fail("duplicate version", NULL, j->values[i].id, NULL, 0);
			return false;
		}
	}
	for (uint32_t i = 0; i < d->version_count; i++) {
		vrx_version_t *v = j->versions + i;
		if (v->previous) {
			uint32_t k = i;
			for (uint32_t n = 0; !j->arrays[k]; n++) {
				vrx_version_id_t prior = j->versions[k].previous;
				if (!prior || n >= d->version_count || (k = lookup(j, prior)) == UINT32_MAX)
					return vrx_logical_fail("missing or cyclic predecessor", NULL, v->id, NULL, prior);
			}
			j->arrays[i] = j->arrays[k];
			v->extent    = j->arrays[k]->extent;
		}
		if (v->extent.kind == VRX_BUFFER_RANGE && !vrx_registry_gpu_range(j->r->resources, v->extent.buffer))
			return vrx_logical_fail("invalid graph buffer extent", NULL, v->id, NULL, 0);
	}
	return true;
}

static bool membership(join_t *j)
{
	vrx_joined_t       *joined = j->r->joined;
	vrx_logical_desc_t *d      = &joined->desc;
	for (uint32_t i = 0; i < d->pass_count; i++) {
		const vrx_logical_pass_t *pass = j->passes + i;
		for (uint32_t p = 0; p < pass->phase_count; p++) {
			const vrx_logical_phase_t *phase = pass->phases + p;
			for (uint32_t a = 0; a < phase->group_count; a++) {
				vrx_work_id_t id = phase->groups[a];
				uint32_t      k  = vrx_find_name(j->groups, d->work_count, id);
				if (k == UINT32_MAX || j->work[k].kind != VRX_WORK_RENDER || joined->payloads[k].render.ordered)
					return vrx_logical_fail("invalid group membership", &(vrx_work_t){.id = id}, 0, NULL, 0);
				joined->payloads[k].render.ordered = true;
			}
		}
	}
	for (uint32_t i = 0; i < d->work_count; i++) {
		if (j->work[i].kind != VRX_WORK_RENDER)
			continue;
		vrx_render_input_t *r = &joined->payloads[i].render;
		if (!r->ordered)
			j->passes[d->pass_count++] = (vrx_logical_pass_t){j->work[i].id, &r->phase, 1};
	}
	return true;
}

static vrx_joined_t *reserve_join(vrx_recording_t *r, size_t bytes, vrx_compile_stats_t *stats)
{
	if (bytes > r->graph_capacity) {
		vrx_joined_t *p = realloc(r->joined, bytes);
		if (!p) {
			vrx_logical_fail("graph join allocation failed", NULL, 0, NULL, 0);
			return NULL;
		}
		r->joined         = p;
		r->graph_capacity = bytes;
	}
	stats->peak_bytes += bytes;
	return memset(r->joined, 0, bytes);
}

static bool publish(join_t *j, uint32_t k, vrx_input_t *in)
{
	vrx_version_t *v = j->versions + k;
	if (in->origin == VRX_HOST_WRITE) {
		if (!vrx_producer_version(j->r->ring, j->r->generation, in->request, in->id, v))
			return vrx_logical_fail("expired graph reservation", NULL, in->id, NULL, 0);
		in->extent = v->extent;
	} else
		*v = (vrx_version_t){.id = in->id, .extent = in->extent, .origin = in->origin, .previous = in->previous};
	if (in->array.kind == VRX_ALLOC_INSTANCE && in->origin != VRX_HOST_WRITE) {
		const vrx_table_binding_t *t = vrx_registry_table(j->r->resources, in->extent.buffer.buffer, true);
		if (!t)
			return vrx_logical_fail("unavailable resident table", NULL, in->id, NULL, 0);
		uint32_t slot                     = t->handle.id & 255u;
		j->r->ring->uploads->tables[slot] = *t;
		in->owner                         = VRX_RESIDENT_OWNER | slot;
	}
	if (!in->previous)
		j->arrays[k] = in;
	return true;
}

static bool transient_inputs(join_t *j, const vrx_plan_buffer_t *rules, vrx_input_t *inputs, vrx_compile_stats_t *stats)
{
	vrx_recording_t           *r                          = j->r;
	const vrx_plan_schedule_t *s                          = r->plan.schedule;
	vrx_transient_t            sizes[VRX_TRANSIENT_LIMIT] = {0};
	for (size_t i = 0; i < r->limits.workers; i++)
		for (event_t *a = r->workers[i].log->first; a; a = a->next) {
			if (a->kind != RESIZE)
				continue;
			uint32_t n = vrx_transient_index(s, a->size.slot);
			if (!n || sizes[n - 1].slot)
				return vrx_logical_fail("unknown or duplicate transient resize", NULL, 0, NULL, 0);
			sizes[n - 1] = a->size;
		}
	uint32_t slot = r->ring->frame_index;
	if (!vrx_transient_bind(r->resources, slot, r->generation, s, sizes, &stats->transient))
		return vrx_logical_fail("invalid transient size or allocation failure", NULL, 0, NULL, 0);
	const vrx_transient_frame_t *frame = vrx_registry_transients(r->resources, slot);
	const vrx_logical_desc_t    *d     = j->definition->desc;
	for (uint32_t i = 0; i < d->version_count; i++) {
		const vrx_version_t *v = d->versions + i;
		uint32_t             n = vrx_transient_index(s, v->slot);
		if (!n || v->previous)
			continue;
		const vrx_resolved_buffer_t *b  = &frame->bindings[n - 1].buffer;
		vrx_input_t                 *in = inputs + i;
		*in                             = (vrx_input_t){.id = v->id, .extent = v->extent, .origin = VRX_PRODUCED};
		if (b->bytes) {
			vrx_layout_t layout = rules[i].layout;
			if (!layout.stride)
				layout = (vrx_layout_t){0, 1, 1};
			in->extent.buffer = (vrx_buffer_slice_t){b->handle, 0, b->bytes};
			in->array         = (vrx_allocation_t){b->usage & VRX_BUFFER_INDEX ? VRX_ALLOC_INDEX : VRX_ALLOC_VERTEX, b->bytes / layout.stride, layout};
		} else
			in->extent.texture.texture.id = b->handle.id;
		if (!publish(j, i, in))
			return false;
	}
	return true;
}

/* Index only the changing values. The plan already owns the work and
 * version indices, group membership, predecessors and color actions. */
static bool join_plan_inputs(vrx_recording_t *r, const vrx_logical_t *definition, const vrx_plan_buffer_t *rules, uint32_t max_operands, const vrx_device_t *device, vrx_compile_stats_t *stats)
{
	const vrx_logical_desc_t *d     = definition->desc;
	size_t                    count = d->work_count, values = d->version_count;
	/* Alias sorting finishes before the first group's operands are resolved. */
	typedef union {
		uint32_t     index;
		vrx_access_t operand;
	} scratch_t;
	size_t indices, operands, bytes = sizeof(vrx_joined_t);
	struct {
		size_t payloads, versions, arrays, scratch, inputs;
	} offset;
	bool transients = r->plan.schedule->transient_count != 0;
	if (!vrx_layout_size(values, sizeof(uint32_t[2]), &indices) ||
	    !vrx_layout_size(max_operands, sizeof(vrx_access_t), &operands) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.payloads, vrx_work_input_t, count) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.versions, vrx_version_t, values) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.arrays, const vrx_input_t *, values) ||
	    !vrx_layout_append(&bytes, &offset.scratch, indices > operands ? indices : operands, 1, _Alignof(scratch_t)) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.inputs, vrx_input_t, transients ? values : 0))
		return vrx_logical_fail("graph join layout overflow", NULL, 0, NULL, 0);
	vrx_joined_t *s = reserve_join(r, bytes, stats);
	if (!s)
		return false;
	join_t j    = {.r = r, .definition = definition};
	s->payloads = vrx_layout_at(s, offset.payloads);
	j.versions  = vrx_layout_at(s, offset.versions);
	s->arrays = j.arrays = vrx_layout_at(s, offset.arrays);
	s->operands          = vrx_layout_at(s, offset.scratch);
	s->desc              = *d;
	s->desc.versions     = j.versions;
	r->group_count       = count;
	if (transients && !transient_inputs(&j, rules, vrx_layout_at(s, offset.inputs), stats))
		return false;
	for (uint32_t i = 0; i < count; ++i) {
		const vrx_work_t *w = d->work + i;
		if (!w->render)
			continue;
		vrx_version_id_t id = w->render->attachments->output;
		if (j.versions[lookup(&j, id)].id)
			continue;
		if (!r->target.texture.id)
			return vrx_logical_fail("missing frame color", w, id, NULL, 0);
		j.versions[lookup(&j, id)] = (vrx_version_t){.id = id, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = r->target}};
	}
	for (size_t i = 0; i < r->limits.workers; ++i) {
		for (event_t *a = r->workers[i].log->first; a; a = a->next) {
			if (a->kind == RESIZE) {
				if (!transients)
					return vrx_logical_fail("unknown transient resize", NULL, 0, NULL, 0);
				continue;
			}
			if (a->kind == INPUT) {
				vrx_version_id_t id = a->input.id;
				uint32_t         k  = lookup(&j, id);
				if (k == UINT32_MAX || j.versions[k].id || d->versions[k].previous)
					return vrx_logical_fail("unknown or duplicate plan binding", NULL, id, NULL, 0);
				if (!publish(&j, k, &a->input))
					return false;
			} else {
				vrx_work_id_t id = a->compute.id;
				uint32_t      k  = vrx_work_index(definition, id);
				if (k == UINT32_MAX || d->work[k].kind != VRX_WORK_COMPUTE || s->payloads[k].dispatch.command.pipeline.id)
					return vrx_logical_fail("unknown or duplicate plan dispatch", &(vrx_work_t){.id = id}, 0, NULL, 0);
				s->payloads[k].dispatch.command = a->compute.command;
			}
		}
	}
	for (uint32_t i = 0; i < values; ++i) {
		const vrx_version_t *v = d->versions + i;
		if (v->previous)
			j.versions[i] = (vrx_version_t){.id = v->id, .previous = v->previous};
		else if (!j.versions[i].id)
			return vrx_logical_fail("missing plan binding", NULL, v->id, NULL, 0);
	}
	if (!resolve_inputs(&j))
		return false;
	for (size_t i = 0; i < r->limits.workers; ++i)
		for (uint32_t p = 0; p < r->workers[i].count; ++p)
			if (!resolve_draw(&j, r->workers[i].log->draws + p, device))
				return false;
	return true;
}

bool vrx_recording_join_inputs(vrx_recording_t *r, const vrx_logical_t *definition, const vrx_plan_buffer_t *rules, uint32_t max_operands, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	uint32_t n[DECLARATION_KINDS] = {0};
	for (size_t i = 0; i < r->limits.workers; i++) {
		log_t *l = r->workers[i].log;
		stats->peak_bytes += sizeof(log_t) + l->capacity - l->top + r->workers[i].count * sizeof(vrx_draw_input_t);
		if (definition)
			continue;
		for (unsigned k = 0; k < DECLARATION_KINDS; k++) {
			if (l->counts[k] > UINT32_MAX - n[k])
				return vrx_logical_fail("graph declaration limit exceeded", NULL, 0, NULL, 0);
			n[k] += l->counts[k];
		}
	}
	if (definition)
		return join_plan_inputs(r, definition, rules, max_operands, &snapshot->device, stats);
	uint64_t count = (uint64_t)n[RENDER] + n[COPY] + n[DISPATCH], values = (uint64_t)n[INPUT] + n[RENDER];
	if (count > 65536 || n[PASS] > n[RENDER] || values > UINT32_MAX)
		return vrx_logical_fail("graph declaration limit exceeded", NULL, 0, NULL, 0);
	/* The group limit bounds the sum of copy and dispatch operands. */
	size_t accesses = 2 * n[COPY] + 3 * VRX_COMPUTE_BINDINGS * n[DISPATCH];
	size_t bytes    = sizeof(vrx_joined_t);
	struct {
		size_t groups, values, work, payloads, versions, arrays, passes, edges, roots, access, dispatch;
	} offset;
	if (!VRX_LAYOUT_COLUMN(bytes, offset.groups, vrx_name_t, count) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.values, vrx_name_t, values) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.work, vrx_work_t, count) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.payloads, vrx_work_input_t, count) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.versions, vrx_version_t, values) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.arrays, const vrx_input_t *, values) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.passes, vrx_logical_pass_t, n[RENDER]) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.edges, vrx_edge_t, n[EDGE]) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.roots, vrx_root_t, n[ROOT]) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.access, vrx_access_t, accesses) ||
	    !VRX_LAYOUT_COLUMN(bytes, offset.dispatch, vrx_dispatch_t, n[DISPATCH]))
		return vrx_logical_fail("graph join layout overflow", NULL, 0, NULL, 0);
	vrx_joined_t *s = reserve_join(r, bytes, stats);
	if (!s)
		return false;
	join_t j = {.r = r};
	s->names = j.groups = vrx_layout_at(s, offset.groups);
	j.values            = vrx_layout_at(s, offset.values);
	j.work              = vrx_layout_at(s, offset.work);
	s->payloads         = vrx_layout_at(s, offset.payloads);
	j.versions          = vrx_layout_at(s, offset.versions);
	s->arrays = j.arrays  = vrx_layout_at(s, offset.arrays);
	j.passes              = vrx_layout_at(s, offset.passes);
	vrx_edge_t *edges     = vrx_layout_at(s, offset.edges);
	vrx_root_t *roots     = vrx_layout_at(s, offset.roots);
	j.access              = vrx_layout_at(s, offset.access);
	j.dispatch            = vrx_layout_at(s, offset.dispatch);
	vrx_logical_desc_t *d = &s->desc;
	*d                    = (vrx_logical_desc_t){.work = j.work, .versions = j.versions, .passes = j.passes, .edges = edges, .roots = roots};
	for (size_t i = 0; i < r->limits.workers; i++) {
		for (event_t *a = r->workers[i].log->first; a; a = a->next) {
			switch (a->kind) {
			case INPUT:
				if (!publish(&j, d->version_count++, &a->input))
					return false;
				break;
			case RENDER: {
				const vrx_graph_render_t *g     = &a->render;
				uint32_t                  k     = d->work_count++;
				vrx_render_input_t       *input = &s->payloads[k].render;
				input->color                    = (vrx_attachment_t){.view = r->target, .load = g->color.load, .store = g->color.store, .input = g->color.input, .output = g->color.output};
				memcpy(input->color.clear, g->color.clear, sizeof(g->color.clear));
				input->group                   = (vrx_render_group_t){.attachments = &input->color, .attachment_count = 1};
				input->phase                   = (vrx_logical_phase_t){g->id, g->order, &j.work[k].id, 1};
				j.work[k]                      = (vrx_work_t){.id = g->id, .name = g->name, .render = &input->group, .observable = g->observable};
				j.versions[d->version_count++] = (vrx_version_t){.id = g->color.output, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = r->target}};
				break;
			}
			case COPY:
				j.work[d->work_count++] = (vrx_work_t){.id = a->copy.id, .kind = VRX_WORK_COPY, .name = a->copy.name, .observable = a->copy.observable};
				break;
			case DISPATCH:
				j.work[d->work_count++] = (vrx_work_t){.id = a->dispatch.id, .kind = VRX_WORK_COMPUTE, .name = a->dispatch.name, .observable = a->dispatch.observable};
				break;
			case PASS:
				j.passes[d->pass_count++] = a->pass;
				break;
			case EDGE:
				edges[d->edge_count++] = a->edge;
				break;
			case ROOT:
				roots[d->root_count++] = a->root;
				break;
			case RESIZE:
				abort();
			}
		}
	}
	r->group_count = d->work_count;
	if (!vrx_index_work(d, j.groups)) {
		for (unsigned k = 1; k < count; k++)
			if (j.groups[k].id == j.groups[k - 1].id)
				return vrx_logical_fail("duplicate work ID", j.work + j.groups[k].index, 0, NULL, 0);
		return false;
	}
	if (!resolve_inputs(&j) || !membership(&j))
		return false;
	unsigned k = 0;
	for (size_t i = 0; i < r->limits.workers; i++) {
		vrx_worker_t *w = r->workers + i;
		for (event_t *a = w->log->first; a; a = a->next) {
			if (a->kind == RENDER)
				k++;
			if (a->kind == COPY) {
				vrx_work_t *op = j.work + k++;
				op->accesses   = j.access;
				if (!access(&j, op, a->copy.source, a->copy.read, VRX_READ) || !access(&j, op, a->copy.destination, a->copy.write, VRX_WRITE))
					return false;
			}
			if (a->kind == DISPATCH && !resolve_dispatch(&j, j.work + k++, &a->dispatch))
				return false;
		}
	}
	/* Every copy declaration must be resolved, including later workers. */
	for (size_t i = 0; i < r->limits.workers; i++) {
		vrx_worker_t *w = r->workers + i;
		for (uint32_t p = 0; p < w->count; p++)
			if (!resolve_draw(&j, w->log->draws + p, &snapshot->device))
				return false;
	}
	return true;
}
