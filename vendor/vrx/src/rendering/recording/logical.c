#include "declarations.h"
#include "../resources/versions.h"
#include "../resources/geometry.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static _Thread_local char diagnostic[512];

void vrx_logical_clear(void)
{
	diagnostic[0] = 0;
}

const char *vrx_logical_error(void)
{
	return diagnostic;
}

bool vrx_logical_fail(const char *reason, const vrx_work_t *a, vrx_version_id_t x,
const vrx_work_t *b, vrx_version_id_t y)
{
	char *p = diagnostic;
	p += snprintf(p, 96, "%.90s", reason);
	const vrx_work_t *work[]     = {a, b};
	vrx_version_id_t  versions[] = {x, y};
	for (unsigned i = 0; i < 2; ++i) {
		const vrx_work_t *w = work[i];
		if (w)
			p += snprintf(p, 144, " [%.112s #%" PRIu32 "]", w->name ? w->name : "work", w->id);
		if (versions[i])
			p += snprintf(p, 48, " version %" PRIu64, versions[i]);
	}
	return false;
}

/* Preserve the name indices for graph analysis. Array positions never
 * select a version or imply execution order. */
typedef struct {
	vrx_logical_t        view;
	const vrx_name_t    *versions, *work;
	const vrx_prefix_t **commands;
	vrx_name_t           names[]; /* Owned only by standalone analysis. */
} indexed_t;

typedef struct {
	const vrx_logical_desc_t *desc;
	const vrx_name_t         *versions, *work;
	vrx_work_group_t         *groups;
	const vrx_work_t        **prefixes;
	const vrx_prefix_t      **commands;
	const vrx_root_set_t     *choices;
	uint32_t                  choice_count;
	const vrx_work_input_t   *payloads;
} builder_t;

static int compare(const void *a, const void *b)
{
	uint64_t x = ((const vrx_name_t *)a)->id, y = ((const vrx_name_t *)b)->id;
	return (x > y) - (x < y);
}

bool vrx_unique_names(vrx_name_t *names, uint32_t count)
{
	if (!count)
		return true;
	qsort(names, count, sizeof(*names), compare);
	for (uint32_t i = 1; i < count; ++i)
		if (names[i].id == names[i - 1].id)
			return false;
	return names[0].id != 0;
}

static const vrx_name_t *find(const vrx_name_t *names, uint32_t count, uint64_t id)
{
	/* Dense IDs need no search. Still return the original, unsorted index. */
	if (id && id <= count && names[id - 1].id == id)
		return names + id - 1;
	return count ? bsearch(&(vrx_name_t){.id = id}, names, count, sizeof(*names), compare) : NULL;
}

bool vrx_index_work(const vrx_logical_desc_t *d, vrx_name_t *names)
{
	for (uint32_t i = 0; i < d->work_count; ++i)
		names[i] = (vrx_name_t){d->work[i].id, i};
	return vrx_unique_names(names, d->work_count);
}

uint32_t vrx_find_name(const vrx_name_t *names, uint32_t count, uint64_t id)
{
	const vrx_name_t *match = find(names, count, id);
	return match ? match->index : UINT32_MAX;
}

uint32_t vrx_work_index(const vrx_logical_t *logical, vrx_work_id_t id)
{
	return vrx_find_name(((const indexed_t *)logical)->work, logical->desc->work_count, id);
}

uint32_t vrx_version_index(const vrx_logical_t *logical, vrx_version_id_t id)
{
	return vrx_find_name(((const indexed_t *)logical)->versions, logical->desc->version_count, id);
}

const vrx_prefix_t *vrx_indexed_prefix(const vrx_logical_t *logical, uint32_t k)
{
	const indexed_t *index = (const indexed_t *)logical;
	return index->commands ? index->commands[k] : NULL;
}

static const vrx_version_t *version(const builder_t *b, vrx_version_id_t id)
{
	const vrx_name_t *n = find(b->versions, b->desc->version_count, id);
	return n ? &b->desc->versions[n->index] : NULL;
}

static vrx_work_group_t *group(const builder_t *b, vrx_work_id_t id)
{
	const vrx_name_t *n = find(b->work, b->desc->work_count, id);
	return n ? &b->groups[n->index] : NULL;
}

static bool input(const vrx_version_t *v)
{
	bool frame = v->origin == VRX_HOST_WRITE || v->origin == VRX_GENERATED_WRITE;
	if (!vrx_region_valid(v->extent) || frame != !!v->write.ring || (v->slot && (frame || vrx_region_backing(v->extent))))
		return false;
	switch (v->origin) {
	case VRX_PRODUCED:
		return true;
	case VRX_IMPORTED_INITIALIZED:
		return v->slot || vrx_region_backing(v->extent);
	case VRX_HOST_WRITE:
	case VRX_GENERATED_WRITE:
		return vrx_upload_version_current(v);
	}
	return false;
}

static bool membership(builder_t *b)
{
	const vrx_logical_desc_t *d = b->desc;
	/* Nonempty phases and passes must each own at least one render group. */
	if (d->pass_count > d->work_count)
		return false;
	vrx_name_t *passes = calloc(d->pass_count, sizeof(*passes));
	vrx_name_t *phases = calloc(d->work_count, sizeof(*phases));
	bool        ok     = false;
	uint32_t    count  = 0;
	if ((d->pass_count && !passes) || (d->work_count && !phases))
		goto done;
	for (uint32_t i = 0; i < d->pass_count; ++i) {
		const vrx_logical_pass_t *p = d->passes + i;
		if (!p->phases || !p->phase_count || p->phase_count > d->work_count - count)
			goto done;
		passes[i].id = p->id;
		for (uint32_t j = 0; j < p->phase_count; ++j) {
			const vrx_logical_phase_t *phase = p->phases + j;
			if ((unsigned)phase->order > VRX_PHASE_UNORDERED || !phase->groups || !phase->group_count)
				goto done;
			phases[count++].id = phase->id;
			for (uint32_t k = 0; k < phase->group_count; ++k) {
				vrx_work_group_t *g = group(b, phase->groups[k]);
				if (!g || g->work->kind != VRX_WORK_RENDER || g->phase)
					goto done;
				g->pass  = p->id;
				g->phase = phase->id;
				g->order = phase->order;
			}
		}
	}
	ok = vrx_unique_names(passes, d->pass_count) && vrx_unique_names(phases, count);
done:
	free(phases);
	free(passes);
	return ok;
}

static bool output_size(const vrx_version_t *v, uint64_t bytes)
{
	return v && v->origin == VRX_PRODUCED && v->extent.kind == VRX_BUFFER_RANGE && v->extent.buffer.byte_size == bytes;
}

static bool overlap(const vrx_version_t *a, const vrx_version_t *b)
{
	return vrx_same_storage(a, b) && vrx_region_intersection(a->extent, b->extent).kind;
}

static bool prefix(builder_t *b, const vrx_work_t *w)
{
	const vrx_prefix_t  *p       = w->prefix;
	const vrx_version_t *records = version(b, p->records), *count = version(b, p->count), *overflow = version(b, p->overflow);
	bool                 run   = p->mode != VRX_INDIRECT_SINGLE;
	uint64_t             bytes = run ? 8 + (uint64_t)p->command_capacity * sizeof(vrx_indexed_arguments_t) : p->index_count ? sizeof(vrx_indexed_arguments_t) :
	                                                                                                                          4;
	if ((unsigned)p->mode > VRX_INDIRECT_COUNTED || run != !!p->command_capacity || (run && !p->index_count) ||
	    !p->capacity || !p->stride || !output_size(records, (uint64_t)p->capacity * p->stride) ||
	    !!p->index_count != !!p->instances || (p->index_count && (p->stride != 16 || !version(b, p->instances))) ||
	    !output_size(count, bytes) || !output_size(overflow, run ? 8 : 4) ||
	    (count->extent.buffer.byte_offset | overflow->extent.buffer.byte_offset) % 4 ||
	    records == count || records == overflow || count == overflow ||
	    overlap(records, count) || overlap(records, overflow) || overlap(count, overflow))
		return vrx_logical_fail("invalid bounded output", w, p->records, NULL, 0);

	/* Overflow remains visible in every legal projection. */
	for (uint32_t c = 0; c < b->choice_count; c++) {
		vrx_root_set_t set = b->choices[c];
		uint32_t       i   = 0;
		while (i < set.count && set.roots[i].version != p->overflow)
			++i;
		if (i == set.count)
			return vrx_logical_fail("missing overflow root", w, p->overflow, NULL, 0);
	}
	size_t index = records - b->desc->versions;
	if (b->prefixes[index])
		return vrx_logical_fail("ambiguous writes to bounded output", w, p->records, b->prefixes[index], 0);
	b->prefixes[index] = w;
	if (p->index_count) {
		size_t k = count - b->desc->versions;
		if (!b->commands)
			b->commands = calloc(b->desc->version_count, sizeof(*b->commands));
		if (!b->commands || b->commands[k])
			return vrx_logical_fail("invalid indexed prefix", w, p->count, NULL, 0);
		b->commands[k] = p;
	}
	return true;
}

static bool declarations(builder_t *b)
{
	const vrx_logical_desc_t    *d    = b->desc;
	const vrx_gring_allocator_t *ring = NULL;
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = d->versions + i;
		if (!input(v) || (v->write.ring && ring && v->write.ring != ring))
			return vrx_logical_fail("invalid or expired version", NULL, v->id, NULL, 0);
		if (v->write.ring)
			ring = v->write.ring;
	}
	for (uint32_t i = 0; i < d->work_count; ++i) {
		const vrx_work_t *w = &d->work[i];
		if ((unsigned)w->kind > VRX_WORK_COMPUTE || !!w->render != (w->kind == VRX_WORK_RENDER) ||
		    (w->dispatch && w->kind != VRX_WORK_COMPUTE) || (w->access_count && !w->accesses) || (w->prefix && w->kind != VRX_WORK_COMPUTE) ||
		    (w->requirements & ~(VRX_REQUIRE_COMPUTE | VRX_REQUIRE_INDIRECT | VRX_REQUIRE_INDIRECT_COUNT | VRX_REQUIRE_STORAGE_IMAGE)) ||
		    !!w->scratch_bytes != !!w->scratch_alignment || (w->scratch_alignment & (w->scratch_alignment - 1)))
			return vrx_logical_fail("invalid work declaration", w, 0, NULL, 0);
		b->groups[i] = (vrx_work_group_t){.work = w, .observable = w->observable, .requirements = w->requirements | (w->kind == VRX_WORK_COMPUTE ? VRX_REQUIRE_COMPUTE : 0)};
	}
	if (!membership(b))
		return false;
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t *v = d->versions + i;
		if (!v->previous)
			continue;
		const vrx_version_t *old    = version(b, v->previous);
		vrx_region_t         extent = v->extent;
		if (!old || v->origin != VRX_PRODUCED || extent.kind != VRX_BUFFER_RANGE ||
		    !vrx_same_storage(old, v) || !vrx_region_resolve(old->extent, &extent) ||
		    old->extent.buffer.byte_size != extent.buffer.byte_size)
			return vrx_logical_fail("invalid partial update", NULL, v->id, NULL, v->previous);
	}
	for (uint32_t i = 0; i < d->edge_count; ++i)
		if (!group(b, d->edges[i].before) || !group(b, d->edges[i].after))
			return vrx_logical_fail("unknown order endpoint", &(vrx_work_t){.id = d->edges[i].before}, 0, &(vrx_work_t){.id = d->edges[i].after}, 0);
	for (uint32_t i = 0; i < d->work_count; ++i) {
		const vrx_work_t *w = d->work + i;
		if ((w->render && !b->groups[i].phase) || (w->prefix && !prefix(b, w)))
			return false;
	}
	return true;
}

bool vrx_check_roots(const vrx_logical_t *logical, const vrx_root_t *roots, uint32_t count)
{
	const indexed_t *indexed = (const indexed_t *)logical;
	for (uint32_t i = 0; i < count; ++i) {
		const vrx_root_t *r = roots + i;
		const vrx_name_t *n = find(indexed->versions, logical->desc->version_count, r->version);
		if (!n)
			return vrx_logical_fail("undeclared root read", NULL, r->version, NULL, 0);
		vrx_region_t extent = logical->desc->versions[n->index].extent;
		if ((unsigned)r->kind > VRX_ROOT_READBACK ||
		    (r->kind == VRX_ROOT_PRESENT && (extent.kind != VRX_TEXTURE_RANGE || extent.texture.aspects != VRX_ASPECT_COLOR)))
			return vrx_logical_fail("invalid root", NULL, r->version, NULL, 0);
	}
	return true;
}

static bool compatible(vrx_work_kind_t kind, const vrx_access_t *a, bool read)
{
	bool buffer = a->range.kind == VRX_BUFFER_RANGE;
	bool shader = kind == VRX_WORK_COMPUTE ? a->stage == VRX_STAGE_COMPUTE :
	                                         kind == VRX_WORK_RENDER && (a->stage == VRX_STAGE_VERTEX || a->stage == VRX_STAGE_FRAGMENT);
	switch (a->role) {
	case VRX_ACCESS_VERTEX:
	case VRX_ACCESS_INDEX:
		return read && buffer && kind == VRX_WORK_RENDER && a->stage == VRX_STAGE_INPUT;
	case VRX_ACCESS_UNIFORM:
		return read && buffer && shader;
	case VRX_ACCESS_STORAGE:
		return shader;
	case VRX_ACCESS_INDIRECT:
		return read && buffer && kind != VRX_WORK_COPY && a->stage == VRX_STAGE_INDIRECT;
	case VRX_ACCESS_SAMPLED:
		return read && !buffer && shader;
	case VRX_ACCESS_ATTACHMENT:
		return !buffer && kind == VRX_WORK_RENDER && a->stage == VRX_STAGE_ATTACHMENT;
	case VRX_ACCESS_TRANSFER:
		return kind == VRX_WORK_COPY && a->stage == VRX_STAGE_TRANSFER;
	}
	return false;
}

typedef struct {
	const builder_t  *builder;
	vrx_work_group_t *group;
	vrx_access_t     *items;
	size_t            used;
} expansion_t;

/* Both declared and pre-resolved packet reads imply capabilities. */
static inline void record_requirements(expansion_t *e, const vrx_access_t *a)
{
	if (a->role == VRX_ACCESS_STORAGE && a->range.kind == VRX_TEXTURE_RANGE)
		e->group->requirements |= VRX_REQUIRE_STORAGE_IMAGE;
	if (a->role == VRX_ACCESS_INDIRECT)
		e->group->requirements |= VRX_REQUIRE_INDIRECT;
}

static bool add(expansion_t *e, vrx_access_t a)
{
	const builder_t     *b    = e->builder;
	const vrx_version_t *v    = version(b, a.version);
	bool                 read = a.intent == VRX_READ || a.intent == VRX_READ_PREFIX;
	if (!v || (unsigned)a.intent > VRX_WRITE_PREFIX || (!read && (v->origin != VRX_PRODUCED || (v->previous && a.intent != VRX_WRITE))) ||
	    !vrx_region_resolve(v->extent, &a.range) || !compatible(e->group->work->kind, &a, read))
		return vrx_logical_fail(read ? "undeclared or invalid read" : "undeclared or invalid write", e->group->work, a.version, NULL, 0);
	const vrx_work_t *writer = b->payloads ? NULL : b->prefixes[v - b->desc->versions];
	if (writer) {
		if (a.count != writer->prefix->count || a.intent != (read ? VRX_READ_PREFIX : VRX_WRITE_PREFIX) ||
		    a.range.buffer.byte_size != v->extent.buffer.byte_size)
			return vrx_logical_fail("invalid bounded access", e->group->work, a.version, writer, a.count);
	} else if (a.count || a.intent == VRX_READ_PREFIX || a.intent == VRX_WRITE_PREFIX)
		return vrx_logical_fail("undeclared prefix", e->group->work, a.version, NULL, a.count);
	if (a.role == VRX_ACCESS_INDIRECT && b->commands) {
		const vrx_prefix_t *p = b->commands[v - b->desc->versions];
		if (p && p->mode == VRX_INDIRECT_COUNTED)
			e->group->requirements |= VRX_REQUIRE_INDIRECT_COUNT;
	}
	record_requirements(e, &a);
	e->items[e->used++] = a;
	return true;
}

static bool attachment(expansion_t *e, const vrx_attachment_t *a)
{
	if (a->load == VRX_LOAD && !a->input)
		return vrx_logical_fail("undeclared attachment read", e->group->work, a->output, NULL, 0);
	if ((unsigned)a->load > VRX_LOAD_DISCARD || (unsigned)a->store > VRX_STORE_DISCARD ||
	    (a->load == VRX_LOAD) != !!a->input || a->input == a->output)
		return false;
	vrx_access_t use = {.version = a->input, .stage = VRX_STAGE_ATTACHMENT, .role = VRX_ACCESS_ATTACHMENT, .range = {.kind = VRX_TEXTURE_RANGE, .texture = a->view}};
	if (a->input && !add(e, use))
		return false;
	use.version = a->output;
	use.intent  = a->store == VRX_STORE && a->load != VRX_LOAD_DISCARD ? VRX_WRITE : VRX_MAY_WRITE;
	return add(e, use);
}

static bool samples(expansion_t *e, vrx_material_views_t material, const vrx_version_id_t *versions)
{
	for (uint32_t i = 0; i < material.count; i++) {
		if (!material.views[i].texture.id ||
		    !add(e, (vrx_access_t){.version = versions[i], .stage = VRX_STAGE_FRAGMENT, .role = VRX_ACCESS_SAMPLED, .range = {.kind = VRX_TEXTURE_RANGE, .texture = material.views[i]}}))
			return false;
	}
	return true;
}

static bool draw(expansion_t *e, const vrx_logical_draw_t *d, bool storage_write)
{
	const vrx_geometry_t *g       = &d->geometry;
	bool                  indexed = g->index_format != VRX_INDEX_NONE;
	if (indexed != !!d->indices)
		return vrx_logical_fail("undeclared or invalid index read", e->group->work, d->indices, NULL, 0);
	if (!vrx_geometry_layout(g, indexed) ||
	    (d->flags & ~(VRX_BOUNDARY_BEFORE | VRX_SIDE_EFFECT)))
		return false;
	if (d->flags & VRX_SIDE_EFFECT) {
		if (e->group->work->render->draw_count != 1 || (!storage_write && !e->group->work->observable))
			return false;
		e->group->observable = true;
	}
	if (!add(e, (vrx_access_t){.version = d->vertices, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_VERTEX, .range = {.kind = VRX_BUFFER_RANGE, .buffer = g->vertices}}))
		return false;
	if (indexed && !add(e, (vrx_access_t){.version = d->indices, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_INDEX, .range = {.kind = VRX_BUFFER_RANGE, .buffer = g->indices}}))
		return false;
	if (indexed) {
		vrx_buffer_slice_t read = d->instances;
		if (!d->instance_version || !d->instance_count || !d->instance_stride || read.byte_size % d->instance_stride ||
		    d->instance_count > read.byte_size / d->instance_stride)
			return false;
		read.byte_size = d->instance_count * d->instance_stride;
		if (!add(e, (vrx_access_t){.version = d->instance_version, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .range = {.kind = VRX_BUFFER_RANGE, .buffer = read}}))
			return false;
	} else if (d->instance_stride || d->instance_version || d->instances.buffer.id || d->instances.byte_size || d->instances.byte_offset)
		return false;
	return samples(e, d->material, d->samples);
}

/* Joined operands already name checked subranges of the declared arrays.
 * Emit exactly these bytes, including any binding padding. Only material
 * views still need to be matched against the selected texture versions. */
static bool packet_reads(expansion_t *e, const vrx_draw_input_t *in)
{
	const vrx_packet_t *p = in->packet;
	const vrx_work_t   *w = e->group->work;
	if ((p->flags & VRX_SIDE_EFFECT) && (w->render->draw_count != 1 || !w->observable))
		return vrx_logical_fail("side effect needs an observable group of one", w, in->mesh.vertices, NULL, 0);
	const vrx_indexed_packet_t *indexed = p->tag == VRX_INDEXED ? vrx_payload(p) : NULL;
	const vrx_geometry_t       *g       = indexed ? &indexed->geometry : &((const vrx_gcmd_array_t *)vrx_payload(p))->geometry;
	e->items[e->used++]                 = (vrx_access_t){.version = in->mesh.vertices, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_VERTEX, .range = {.kind = VRX_BUFFER_RANGE, .buffer = g->vertices}};
	if (indexed) {
		e->items[e->used++] = (vrx_access_t){.version = in->mesh.indices, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_INDEX, .range = {.kind = VRX_BUFFER_RANGE, .buffer = g->indices}};
		e->items[e->used++] = (vrx_access_t){.version = in->instances, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .range = {.kind = VRX_BUFFER_RANGE, .buffer = {in->instance_buffer, indexed->instance_offset, indexed->instance_bytes}}};
	}
	if (p->flags & VRX_PACKET_INDIRECT) {
		const vrx_argument_input_t *arg  = vrx_argument_input(p);
		vrx_access_t               *read = e->items + e->used++;
		*read                            = (vrx_access_t){.version = arg->version, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT, .range = {.kind = VRX_BUFFER_RANGE, .buffer = arg->arguments}};
		record_requirements(e, read);
	}
	return samples(e, in->material, in->samples);
}

static bool expand(expansion_t *e)
{
	const vrx_work_t *w             = e->group->work;
	bool              storage_write = false;
	for (uint32_t i = 0; i < w->access_count; ++i) {
		vrx_access_t a = w->accesses[i];
		/* Attachment validity and bounded writes have a single source. */
		if (a.role == VRX_ACCESS_ATTACHMENT || a.intent == VRX_WRITE_PREFIX || !add(e, a))
			return false;
		if (a.intent == VRX_WRITE || a.intent == VRX_MAY_WRITE)
			storage_write |= a.role == VRX_ACCESS_STORAGE;
	}
	if (w->kind == VRX_WORK_COPY) {
		if (e->used != 2)
			return vrx_logical_fail("expected one copy read and write", w, 0, NULL, 0);
		vrx_access_t *a = e->items;
		if (a[1].intent == VRX_READ) {
			vrx_access_t tmp = a[0];
			a[0]             = a[1];
			a[1]             = tmp;
		}
		if (a[0].intent != VRX_READ || a[1].intent != VRX_WRITE ||
		    a[0].range.kind != VRX_BUFFER_RANGE || a[1].range.kind != VRX_BUFFER_RANGE ||
		    a[0].range.buffer.byte_size != a[1].range.buffer.byte_size ||
		    (vrx_same_storage(version(e->builder, a[0].version), version(e->builder, a[1].version)) &&
		     vrx_region_intersection(a[0].range, a[1].range).kind))
			return vrx_logical_fail("invalid buffer copy", w, a[0].version, NULL, a[1].version);
	}
	if (w->render) {
		const vrx_render_group_t *r = w->render;
		for (uint32_t i = 0; i < r->attachment_count; ++i)
			if (!attachment(e, &r->attachments[i]))
				return false;
		if (e->builder->payloads) {
			for (const vrx_draw_input_t *in = e->builder->payloads[w - e->builder->desc->work].render.first; in; in = in->next)
				if (!packet_reads(e, in))
					return false;
		} else
			for (uint32_t i = 0; i < r->draw_count; ++i)
				if ((i && (r->draws[i].flags & VRX_BOUNDARY_BEFORE)) || !draw(e, &r->draws[i], storage_write))
					return false;
	}
	if (w->prefix) {
		const vrx_prefix_t *p    = w->prefix;
		vrx_access_t        word = {.version = p->count, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_WRITE};
		if (!add(e, word))
			return false;
		word.version = p->overflow;
		if (!add(e, word))
			return false;
		word.version = p->records;
		word.intent  = VRX_WRITE_PREFIX;
		word.count   = p->count;
		if (!add(e, word))
			return false;
	}
	for (size_t i = 0; i < e->used; ++i) {
		if (e->items[i].intent != VRX_READ_PREFIX)
			continue;
		const vrx_version_t *guard = version(e->builder, e->items[i].count);
		size_t               j     = 0;
		while (j < e->used && !(e->items[j].version == e->items[i].count &&
		                        e->items[j].intent == VRX_READ && e->items[j].range.buffer.byte_size == guard->extent.buffer.byte_size))
			++j;
		if (j == e->used)
			return vrx_logical_fail("undeclared count read", w, e->items[i].count, NULL, 0);
	}
	return true;
}

static bool build_group(const builder_t *b, vrx_work_group_t *g)
{
	const vrx_work_t *w        = g->work;
	uint64_t          capacity = (uint64_t)w->access_count + (w->prefix ? 3 : 0);
	if (w->render) {
		const vrx_render_group_t *r = w->render;
		if ((r->attachment_count && !r->attachments) || (r->draw_count && !r->draws && !b->payloads))
			return false;
		capacity += 2ull * r->attachment_count;
		if (b->payloads) {
			capacity += b->payloads[w - b->desc->work].render.reads;
		} else
			for (uint32_t i = 0; i < r->draw_count; ++i) {
				const vrx_logical_draw_t *d = &r->draws[i];
				if (d->material.count && (!d->material.views || !d->samples))
					return vrx_logical_fail("undeclared sampled read", w, 0, NULL, 0);
				capacity += 3ull + d->material.count;
				if (capacity > SIZE_MAX / sizeof(vrx_access_t))
					return false;
			}
	}
	if (capacity > SIZE_MAX / sizeof(vrx_access_t))
		return false;
	vrx_access_t *items = capacity ? malloc(capacity * sizeof(*items)) : NULL;
	g->accesses         = items;
	expansion_t e       = {b, g, items, 0};
	if (capacity && !items)
		return vrx_logical_fail("access allocation failed", w, 0, NULL, 0);
	if (!expand(&e))
		return false;
	g->access_count = e.used;
	return true;
}

void vrx_logical_free(vrx_logical_t *logical)
{
	if (!logical)
		return;
	for (uint32_t i = 0; i < logical->desc->work_count; ++i)
		free((void *)logical->groups[i].accesses);
	free((void *)logical->groups);
	free(((indexed_t *)logical)->commands);
	free(logical);
}

static bool index_declarations(const vrx_logical_desc_t *d, vrx_name_t *names)
{
	vrx_name_t *versions = names + d->work_count;
	for (uint32_t i = 0; i < d->version_count; i++)
		versions[i] = (vrx_name_t){d->versions[i].id, i};
	return vrx_index_work(d, names) && vrx_unique_names(versions, d->version_count);
}

static vrx_logical_t *build(const vrx_logical_desc_t *d, const vrx_joined_t *joined, const vrx_root_set_t *choices, uint32_t choice_count)
{
	vrx_logical_clear();
	if (!d || (d->version_count && !d->versions) || (d->work_count && !d->work) || (d->pass_count && !d->passes) ||
	    (d->edge_count && !d->edges) || (d->root_count && !d->roots)) {
		vrx_logical_fail("missing declaration array", NULL, 0, NULL, 0);
		return NULL;
	}
	size_t     count = joined ? 0 : (size_t)d->version_count + d->work_count;
	indexed_t *index = malloc(sizeof(*index) + count * sizeof(vrx_name_t));
	builder_t  b     = {.desc = d, .choices = choices, .choice_count = choice_count};
	b.groups         = calloc(d->work_count, sizeof(*b.groups));
	if (!index || (d->work_count && !b.groups)) {
		vrx_logical_fail("declaration allocation failed", NULL, 0, NULL, 0);
		free(b.groups);
		free(index);
		return NULL;
	}
	/* Recorded operations borrow the indices that already resolved each
	 * packet. Standalone declarations and plans may declare bounded outputs. */
	b.work     = joined ? joined->names : index->names;
	b.versions = b.work + d->work_count;
	if (joined)
		b.payloads = joined->payloads;
	else
		b.prefixes = calloc(d->version_count, sizeof(*b.prefixes));
	index->view     = (vrx_logical_t){d, b.groups};
	index->work     = b.work;
	index->versions = b.versions;
	bool ok         = joined || !d->version_count || b.prefixes;
	if (!ok)
		vrx_logical_fail("index allocation failed", NULL, 0, NULL, 0);
	else {
		ok = (joined || index_declarations(d, index->names)) && declarations(&b) && vrx_check_roots(&index->view, d->roots, d->root_count);
		if (!ok && !diagnostic[0])
			vrx_logical_fail("invalid logical declarations", NULL, 0, NULL, 0);
	}
	for (uint32_t i = 0; ok && i < d->work_count; ++i) {
		ok = build_group(&b, &b.groups[i]);
		if (!ok && !diagnostic[0])
			vrx_logical_fail("invalid work group", b.groups[i].work, 0, NULL, 0);
	}
	free(b.prefixes);
	index->commands = b.commands;
	if (!ok) {
		vrx_logical_free(&index->view);
		return NULL;
	}
	return &index->view;
}

vrx_logical_t *vrx_logical_build(const vrx_logical_desc_t *d)
{
	if (!d)
		return build(NULL, NULL, NULL, 0);
	return build(d, NULL, &(vrx_root_set_t){.roots = d->roots, .count = d->root_count}, 1);
}

vrx_logical_t *vrx_expand_plan(const vrx_logical_desc_t *d, const vrx_root_set_t *choices, uint32_t count)
{
	return build(d, NULL, choices, count);
}

vrx_logical_t *vrx_expand_recording(const vrx_joined_t *joined)
{
	return build(&joined->desc, joined, NULL, 0);
}
