#include "execution.h"
#include "../../core/refcount.h"
#include "../logical.h"
#include "../resources/transient.h"
#include "../resources/versions.h"
#include <stdlib.h>
#include <string.h>

/* Immutable arrays share one owner. Tracking blocks as they are created
 * also makes partially constructed nested declarations safe to release. */
typedef struct vrx_declarations {
	struct vrx_declarations *next;
	_Alignas(vrx_version_t) unsigned char data[];
} block_t;

static bool exhausted(void)
{
	return vrx_logical_fail("plan allocation failed", NULL, 0, NULL, 0);
}

static void *copy(vrx_execution_plan_t *p, const void *source, size_t count, size_t size)
{
	if (!count)
		return NULL;
	if (!source) {
		vrx_logical_fail("missing declaration array", NULL, 0, NULL, 0);
		return NULL;
	}
	if (count > (SIZE_MAX - sizeof(block_t)) / size) {
		exhausted();
		return NULL;
	}
	block_t *block = malloc(sizeof(*block) + count * size);
	if (!block) {
		exhausted();
		return NULL;
	}
	block->next = p->storage;
	p->storage  = block;
	return memcpy(block->data, source, count * size);
}

#define COPY(array, n) copy(p, array, n, sizeof(*(array)))

static bool capture(vrx_execution_plan_t *p, const vrx_graph_definition_t *d)
{
	vrx_graph_definition_t *out = &p->definition;
	*out                        = *d;
	vrx_work_t         *work    = COPY(d->work, d->work_count);
	vrx_logical_pass_t *passes  = COPY(d->passes, d->pass_count);
	vrx_root_set_t     *choices = COPY(d->choices, d->choice_count);
	out->versions               = COPY(d->versions, d->version_count);
	out->edges                  = COPY(d->edges, d->edge_count);
	out->buffers                = COPY(d->buffers, d->buffer_count);
	out->transients             = COPY(d->transients, d->transient_count);
	if (d->transient_count && !out->transients)
		return false;
	if ((d->version_count && !out->versions) || (d->edge_count && !out->edges) || (d->buffer_count && !out->buffers) ||
	    (d->work_count && !work) || (d->pass_count && !passes) || !choices)
		return false;
	out->work    = work;
	out->passes  = passes;
	out->choices = choices;
	for (uint32_t i = 0; i < d->version_count; ++i) {
		const vrx_version_t     *v = out->versions + i;
		const vrx_frame_write_t *f = &v->write;
		if (!v->slot || !vrx_region_valid(v->extent) || vrx_region_backing(v->extent) || (v->origin != VRX_PRODUCED && v->origin != VRX_IMPORTED_INITIALIZED) ||
		    f->ring || f->generation || f->revision || f->slot || f->request || f->source || f->initialized_bytes)
			return vrx_logical_fail("expected abstract version", NULL, v->id, NULL, 0);
	}
	for (uint32_t i = 0; i < d->work_count; ++i) {
		vrx_work_t *w = work + i;
		if (w->prefix && (w->access_count != 1 || !w->prefix->index_count || !(w->prefix = COPY(w->prefix, 1))))
			return vrx_logical_fail("expected one input for indexed prefix", w, 0, NULL, 0);
		uint32_t operands = w->access_count + (w->prefix ? 3 : 0);
		if (operands > p->max_operands)
			p->max_operands = operands;
		if (w->dispatch || w->scratch_bytes || w->scratch_alignment ||
		    (w->render && (w->render->draws || w->render->draw_count || w->render->attachment_count != 1)))
			return vrx_logical_fail("invalid plan operation", w, 0, NULL, 0);
		if (w->name && !(w->name = COPY(w->name, strlen(w->name) + 1)))
			return false;
		vrx_access_t *accesses = COPY(w->accesses, w->access_count);
		if (w->access_count && !accesses)
			return false;
		/* Whole-version shorthand has no active range union member. */
		for (uint32_t j = 0; j < w->access_count; ++j)
			if (accesses[j].range.kind == VRX_WHOLE_VERSION)
				accesses[j].range = (vrx_region_t){0};
		w->accesses = accesses;
		if (w->render) {
			vrx_render_group_t *r = COPY(w->render, 1);
			if (!r || !(r->attachments = COPY(r->attachments, 1)))
				return false;
			w->render = r;
		}
	}
	for (uint32_t i = 0; i < d->pass_count; ++i) {
		vrx_logical_pass_t  *pass   = passes + i;
		vrx_logical_phase_t *phases = COPY(pass->phases, pass->phase_count);
		if (pass->phase_count && !phases)
			return false;
		pass->phases = phases;
		for (uint32_t j = 0; j < pass->phase_count; ++j) {
			vrx_logical_phase_t *phase = phases + j;
			phase->groups              = COPY(phase->groups, phase->group_count);
			if (phase->group_count && !phase->groups)
				return false;
		}
	}
	for (uint32_t i = 0; i < d->choice_count; ++i) {
		choices[i].roots = COPY(choices[i].roots, choices[i].count);
		if (choices[i].count && !choices[i].roots)
			return false;
	}
	p->desc = (vrx_logical_desc_t){.versions = out->versions, .version_count = d->version_count, .passes = passes, .pass_count = d->pass_count, .work = work, .work_count = d->work_count, .edges = out->edges, .edge_count = d->edge_count};
	return true;
}
#undef COPY

/* An order cut alone requires no memory barrier. Combine the read and
 * write scopes of every hazard carried by a pair, including in-place work. */
static bool synchronization(const vrx_execution_plan_t *p, vrx_plan_schedule_t *s)
{
	const vrx_graph_t *g = s->graph;
	if (!g->dependency_count)
		return true;
	typedef struct {
		uint32_t reads, writes;
	} stages_t;
	stages_t        *stages = calloc(p->desc.work_count, sizeof(*stages));
	vrx_plan_sync_t *sync   = calloc(g->dependency_count, sizeof(*sync));
	if (!stages || !sync) {
		free(stages);
		free(sync);
		return exhausted();
	}
	for (uint32_t i = 0; i < g->live_count; ++i) {
		const vrx_work_group_t *group = g->schedule[i];
		stages_t               *scope = stages + (group - p->logical->groups);
		for (size_t j = 0; j < group->access_count; ++j) {
			const vrx_access_t *a = group->accesses + j;
			if (a->intent == VRX_READ || a->intent == VRX_READ_PREFIX)
				scope->reads |= 1u << a->stage;
			else
				scope->writes |= 1u << a->stage;
		}
	}
	for (size_t i = 0; i < g->dependency_count; ++i) {
		vrx_dependency_t dep = g->dependencies[i];
		stages_t         a   = stages[vrx_work_index(p->logical, dep.before)];
		stages_t         b   = stages[vrx_work_index(p->logical, dep.after)];
		if (dep.reasons & VRX_DEP_WAR)
			sync[i].source |= a.reads;
		if (dep.reasons & (VRX_DEP_RAW | VRX_DEP_WAW))
			sync[i].source |= a.writes;
		if (dep.reasons & VRX_DEP_RAW)
			sync[i].destination |= b.reads;
		if (dep.reasons & (VRX_DEP_WAR | VRX_DEP_WAW))
			sync[i].destination |= b.writes;
	}
	free(stages);
	s->sync = sync;
	return true;
}

/* Both front ends have proved one whole color target per pass, no feedback or
 * resolves and read-only non-attachment inputs. The only internal hazard
 * is therefore an ordered color load. Never step over a device operation
 * or fold an effect into either neighbor. */
bool vrx_physical_pass(const vrx_logical_t *logical, const vrx_execution_t *execution, uint32_t first,
vrx_version_id_t *stored, vrx_plan_pass_t *pass)
{
	const vrx_work_group_t *group = logical->groups + execution->steps[first].group;
	const vrx_attachment_t *a     = group->work->render->attachments;
	if (a->load == VRX_LOAD && a->input != *stored)
		return vrx_logical_fail("selected attachment version is not stored", group->work, a->input, NULL, *stored);
	*pass = (vrx_plan_pass_t){.step = first + 1, .group_count = 1, .color.load = a->load};
	memcpy(pass->color.clear, a->clear, sizeof(a->clear));
#ifndef VRX_SEPARATE_PASSES
	for (uint32_t i = first + 1; i < execution->count && !group->observable && a->store == VRX_STORE; ++i) {
		group = logical->groups + execution->steps[i].group;
		if (group->work->kind != VRX_WORK_RENDER || group->observable)
			break;
		const vrx_attachment_t *next = group->work->render->attachments;
		if (next->load != VRX_LOAD || next->input != a->output)
			break;
		a = next;
		++pass->group_count;
	}
#endif
	pass->color.store = a->store;
	*stored           = a->store == VRX_STORE ? a->output : 0;
	return true;
}

static uint32_t attachment_index(const vrx_execution_plan_t *p, const vrx_plan_schedule_t *s, vrx_version_id_t id)
{
	return vrx_transient_index(s, p->desc.versions[vrx_version_index(p->logical, id)].slot);
}

/* Treat a slot as indivisible across partial updates, even when individual
 * regions die earlier. No native attachment or input can change mid-pass. */
static void lifetimes(const vrx_execution_plan_t *p, const vrx_plan_schedule_t *s, vrx_transient_use_t *uses)
{
	const vrx_graph_t *g = s->graph;
	for (size_t i = 0; i < g->lifetime_count; i++) {
		const vrx_lifetime_t *l = g->lifetimes + i;
		uint32_t              n = attachment_index(p, s, l->version);
		if (!n)
			continue;
		vrx_transient_use_t *u = uses + n - 1;
		if (!u->first || l->first < u->first)
			u->first = l->first;
		if (l->last > u->last)
			u->last = l->last;
	}
	for (uint32_t i = 0; i < s->pass_count; i++) {
		const vrx_plan_pass_t *span = s->passes + i;
		uint32_t               end  = span->step + span->group_count - 1;
		for (uint32_t j = 0; j < s->transient_count; j++) {
			vrx_transient_use_t *u = uses + j;
			if (u->first >= span->step && u->first <= end)
				u->first = span->step;
			if (u->last >= span->step && u->last <= end)
				u->last = end;
		}
	}
}

static bool build_physical_schedule(vrx_execution_plan_t *p, uint32_t choice, const vrx_transient_use_t *contracts)
{
	const vrx_execution_t *execution = p->projections[choice].execution;
	vrx_plan_schedule_t   *s         = p->schedules + choice;
	s->graph                         = p->projections[choice].graph;
	s->transient_count               = p->definition.transient_count;
	s->disable_pooling               = p->definition.disable_pooling;
	vrx_transient_use_t *uses        = copy(p, contracts, s->transient_count, sizeof(*uses));
	if (s->transient_count && !uses)
		return false;
	s->transients = uses;
	if (!synchronization(p, s))
		return false;
	uint32_t count = 0;
	for (uint32_t i = 0; i < execution->count; ++i)
		count += p->desc.work[execution->steps[i].group].kind == VRX_WORK_RENDER;
	vrx_plan_pass_t *passes = calloc(count, sizeof(*passes));
	if (count && !passes)
		return exhausted();
	s->passes                                        = passes;
	vrx_version_id_t stored[VRX_TRANSIENT_LIMIT + 1] = {0};
	for (uint32_t i = 0; i < execution->count; ++i) {
		const vrx_work_group_t *group = p->logical->groups + execution->steps[i].group;
		if (group->work->kind != VRX_WORK_RENDER)
			continue;
		vrx_plan_pass_t *pass   = passes + s->pass_count++;
		uint32_t         target = attachment_index(p, s, group->work->render->attachments->output);
		if (!vrx_physical_pass(p->logical, execution, i, stored + target, pass))
			return false;
		pass->target = target;
		i += pass->group_count - 1;
	}
	vrx_root_set_t set = p->definition.choices[choice];
	for (uint32_t i = 0; i < set.count; ++i) {
		vrx_version_id_t     id = set.roots[i].version;
		const vrx_version_t *v  = p->desc.versions + vrx_version_index(p->logical, id);
		uint32_t             n  = vrx_transient_index(s, v->slot);
		if (v->origin != VRX_PRODUCED || (v->extent.kind == VRX_TEXTURE_RANGE && id != stored[n]) || (n && set.roots[i].kind == VRX_ROOT_PRESENT))
			return vrx_logical_fail("unavailable frame output", NULL, id, NULL, stored[n]);
		if (n)
			uses[n - 1].exported = true;
	}
	if (uses)
		lifetimes(p, s, uses);
	return true;
}

static int compare_binding_keys(const void *a, const void *b)
{
	const vrx_name_t *x = a, *y = b;
	return (x->id > y->id) - (x->id < y->id);
}

/* Resolve sparse slot and parameter names once. Each frame only compares
 * a class member with its representative, never with every earlier member. */
static bool binding_classes(vrx_execution_plan_t *p)
{
	size_t n = p->desc.version_count;
	if (!n)
		return true;
	p->classes       = calloc(n, sizeof(*p->classes));
	vrx_name_t *keys = calloc(n, sizeof(*keys));
	if (!p->classes || !keys) {
		free(keys);
		return exhausted();
	}
	for (unsigned field = 0; field < 2; ++field) {
		for (uint32_t i = 0; i < n; ++i)
			keys[i] = (vrx_name_t){field ? p->rules[i].length_parameter : p->desc.versions[i].slot, i};
		qsort(keys, n, sizeof(*keys), compare_binding_keys);
		uint32_t first = 0;
		for (uint32_t i = 0; i < n; ++i) {
			if (!keys[i].id || keys[i].id != keys[first].id)
				first = i;
			vrx_binding_class_t *c = p->classes + keys[i].index;
			if (field)
				c->length = keys[first].index;
			else
				c->slot = keys[first].index;
		}
	}
	free(keys);
	return true;
}

static bool index_reads(vrx_execution_plan_t *p)
{
	if (!p->desc.work_count)
		return true;
	p->reads = calloc(p->desc.work_count, sizeof(*p->reads));
	if (!p->reads)
		return exhausted();
	for (uint32_t i = 0; i < p->desc.work_count; ++i) {
		const vrx_work_t *w = p->desc.work + i;
		if (!w->render || !w->access_count)
			continue;
		size_t n = 1;
		while (n < w->access_count * 2ull)
			n *= 2;
		vrx_read_index_t *index = p->reads + i;
		index->mask             = n - 1;
		index->heads            = calloc(n + w->access_count, sizeof(uint32_t));
		if (!index->heads)
			return exhausted();
		index->next = index->heads + n;
		for (uint32_t j = w->access_count; j; --j) {
			const vrx_access_t *a = w->accesses + j - 1;
			size_t              k = vrx_read_bucket(index, a->version, a->role);
			index->next[j - 1]    = index->heads[k];
			index->heads[k]       = j;
		}
	}
	return true;
}

static bool build_execution_plan(vrx_execution_plan_t *p, const vrx_graph_definition_t *d, vrx_transient_use_t *contracts)
{
	if (!capture(p, d))
		return false;
	p->logical = vrx_expand_plan(&p->desc, p->definition.choices, d->choice_count);
	p->rules   = calloc(d->version_count, sizeof(*p->rules));
	if (d->version_count && !p->rules)
		return exhausted();
	if (!p->logical || !vrx_graph_check_definition(&p->definition, p->logical, p->rules, contracts))
		return false;
	if (!binding_classes(p) || !index_reads(p))
		return false;
	uint32_t n                    = d->choice_count;
	p->schedules                  = calloc(n, sizeof(*p->schedules));
	vrx_projection_t *projections = calloc(n, sizeof(*projections));
	if (!p->schedules || !projections) {
		free(projections);
		return exhausted();
	}
	vrx_choices_t choices = {p->definition.choices, n};
	if (!vrx_build_render_projections(p->logical, choices, VRX_PLAN, projections)) {
		free(projections);
		return false;
	}
	/* All graph choices now belong to the plan, even if a later
	 * physical pass or synchronization scope cannot be constructed. */
	p->projections = projections;
	for (uint32_t i = 0; i < n; ++i)
		if (!build_physical_schedule(p, i, contracts))
			return false;
	p->revision = vrx_next_generation();
	return p->revision || vrx_logical_fail("plan revision exhausted", NULL, 0, NULL, 0);
}

vrx_execution_plan_t *vrx_plan_compile(const vrx_graph_definition_t *definition)
{
	vrx_logical_clear();
	if (!definition || !definition->choice_count || definition->transient_count > VRX_TRANSIENT_LIMIT || definition->work_count > UINT16_MAX + 1u) {
		vrx_logical_fail("invalid graph definition", NULL, 0, NULL, 0);
		return NULL;
	}
	vrx_execution_plan_t *p = calloc(1, sizeof(*p));
	if (!p) {
		exhausted();
		return NULL;
	}
	atomic_init(&p->references, 1);
	vrx_transient_use_t *contracts = calloc(definition->transient_count, sizeof(*contracts));
	bool                 valid     = (!definition->transient_count || contracts || exhausted()) && build_execution_plan(p, definition, contracts);
	free(contracts);
	if (!valid) {
		vrx_plan_release(p);
		return NULL;
	}
	return p;
}

const vrx_graph_definition_t *vrx_plan_definition(const vrx_execution_plan_t *p)
{
	return &p->definition;
}

vrx_plan_frame_t vrx_plan_frame_acquire(vrx_execution_plan_t *p, uint32_t choice)
{
	if (!p || choice >= p->definition.choice_count) {
		vrx_logical_fail("unsupported root choice", NULL, 0, NULL, 0);
		return (vrx_plan_frame_t){0};
	}
	if (!vrx_refcount_retain(&p->references)) {
		vrx_logical_fail("plan reference limit", NULL, 0, NULL, 0);
		return (vrx_plan_frame_t){0};
	}
	return (vrx_plan_frame_t){p, p->revision, choice, p->schedules + choice};
}

void vrx_plan_frame_release(vrx_plan_frame_t *frame)
{
	vrx_plan_release(frame->plan);
	*frame = (vrx_plan_frame_t){0};
}

void vrx_plan_release(vrx_execution_plan_t *p)
{
	if (!p || !vrx_refcount_release(&p->references))
		return;
	if (p->projections) {
		for (uint32_t i = 0; i < p->definition.choice_count; ++i) {
			vrx_projection_free(p->projections[i]);
			free((void *)p->schedules[i].passes);
			free((void *)p->schedules[i].sync);
		}
		free(p->projections);
	}
	if (p->reads)
		for (uint32_t i = 0; i < p->desc.work_count; ++i)
			free(p->reads[i].heads);
	free(p->reads);
	free(p->classes);
	free(p->rules);
	free(p->schedules);
	vrx_logical_free(p->logical);
	while (p->storage) {
		block_t *next = p->storage->next;
		free(p->storage);
		p->storage = next;
	}
	free(p);
}
