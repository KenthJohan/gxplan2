#pragma once
#include "../../vendor/vrx/tests/support/plan_inputs.h"

/* One table entry per texture that this producer can actually select. */
static unsigned sample_count(const SceneInput *s)
{
#ifdef VRX_BENCH_ELEMENTS
	return s->imports;
#else
	return s->kind == VARIED ? MATERIALS : s->kind == ROCKS || s->kind == PAINTER ? TEXTURES :
	                                                                                1;
#endif
}

static vrx_phase_order_t scene_order(const SceneInput *s)
{
#ifdef VRX_BENCH_GROUPING
	if (s->batch && s->order == ABA)
		return VRX_PHASE_UNORDERED;
#endif
	return s->batch && s->kind != PAINTER ? VRX_PHASE_OPAQUE : VRX_PHASE_STRICT;
}

static vrx_execution_plan_t *compile_scene(const SceneInput *s)
{
	vrx_version_t v[MATERIALS + 4] = {
	plan_buffer(VERTEX_DATA, VERTEX_DATA, s->vertices_B, VRX_IMPORTED_INITIALIZED),
	plan_buffer(INDEX_DATA, INDEX_DATA, s->indices_B, VRX_IMPORTED_INITIALIZED),
	plan_buffer(MATRICES, MATRICES, s->count * 64, VRX_IMPORTED_INITIALIZED),
	plan_image(COLOR, COLOR, VRX_PRODUCED)};
	vrx_plan_buffer_t rules[]             = {{VERTEX_DATA, {0, 20, 4}, 0}, {INDEX_DATA, {0, 2, 2}, 0}, {MATRICES, model_layout, 0}};
	vrx_access_t      uses[MATERIALS + 3] = {plan_read(VERTEX_DATA, VRX_ACCESS_VERTEX), plan_read(INDEX_DATA, VRX_ACCESS_INDEX), plan_read(MATRICES, VRX_ACCESS_STORAGE)};
	unsigned          n                   = sample_count(s);
	for (unsigned j = 0; j < n; j++) {
		v[4 + j]    = plan_image(SAMPLE_BASE + j, SAMPLE_BASE + j, VRX_IMPORTED_INITIALIZED);
		uses[3 + j] = plan_read(SAMPLE_BASE + j, VRX_ACCESS_SAMPLED);
	}
	vrx_attachment_t color     = plan_color(0, COLOR);
	color.clear[2]             = 0;
	vrx_render_group_t  render = {.attachments = &color, .attachment_count = 1};
	vrx_work_t          work   = {.id = 1, .render = &render, .accesses = uses, .access_count = 3 + n};
	vrx_logical_phase_t phase  = {1, scene_order(s), &work.id, 1};
	vrx_logical_pass_t  pass   = {1, &phase, 1};
	vrx_root_t          output = {VRX_ROOT_EXPORT, COLOR};
	vrx_root_set_t      choice = {&output, 1};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = n + 4, .buffers = rules, .buffer_count = 3, .work = &work, .work_count = 1, .passes = &pass, .pass_count = 1, .choices = &choice, .choice_count = 1});
}

static inline void *bind_scene(const SceneInput *s, vrx_encoder_t e, const vrx_buffer_slice_t *resident)
{
	if (s->controls.recording == FRESH_GRAPH) {
		CHECK(vrx_graph_render(e, &(vrx_graph_render_t){.id = 1, .color = {.output = COLOR, .clear = {0, 0, 0, 1}}, .order = scene_order(s)}));
		CHECK(vrx_graph_root(e, VRX_ROOT_EXPORT, COLOR));
	}
	for (unsigned j = 0; j < sample_count(s); j++)
		CHECK(vrx_graph_texture(e, SAMPLE_BASE + j, s->samples[j]));
	if (s->resident) {
		CHECK(vrx_graph_vertices(e, VERTEX_DATA, &(vrx_vertex_range_t){.buffer = resident[0].buffer, .offset = resident[0].byte_offset, .count = s->meshes * 3, .stride = 20, .origin = VRX_IMPORTED_INITIALIZED}));
		CHECK(vrx_graph_indices(e, INDEX_DATA, resident[1], VRX_INDEX_U16, VRX_IMPORTED_INITIALIZED));
	} else {
		void *v = vrx_graph_alloc(e, VERTEX_DATA, &(vrx_allocation_t){VRX_ALLOC_VERTEX, s->meshes * 3, {0, 20, 4}});
		void *i = vrx_graph_alloc(e, INDEX_DATA, &(vrx_allocation_t){VRX_ALLOC_INDEX, s->indices_B / 2, {0, 2, 2}});
		CHECK(v && i);
		memcpy(v, s->vertices, s->vertices_B);
		memcpy(i, s->indices, s->indices_B);
	}
	return vrx_graph_alloc(e, MATRICES, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, s->count, model_layout});
}

static inline void graph_draw(vrx_encoder_t e, Binding b, unsigned first, unsigned count, bool batch, unsigned argument)
{
	vrx_version_id_t sample = SAMPLE_BASE + b.material;
	CHECK(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
	                                .id = 1, .bindings = {.slots.material = b.material, .sequence = first, .samples = &sample, .sample_count = 1}, .mesh = {VERTEX_DATA, INDEX_DATA}, .instances = MATRICES, .vertex_range = {3 * b.mesh, 3}, .index_range = {3 * b.mesh, 3}, .instance_range = {first, count}, .arguments = argument ? SAMPLE_BASE + MATERIALS : 0, .argument_offset = argument ? (argument - 1) * 20 : 0, .flags = batch && !argument ? VRX_GCMD_INDEXED_BATCHABLE : 0}));
}
