#include "../../../support/rendering/model.h"
#include "graph.h"
#include "../../../support/rendering/vertex.h"
#include <SDL3/SDL_error.h>

_Static_assert(sizeof(Vec2) == 8 && sizeof(vertex_t) == 20, "Match the storage layout in arrows.comp");

enum { OVERLAY = 1,
	SCENE,
	GENERATE };
enum { MESH_VERTICES = 1,
	MESH_INDICES,
	MODELS,
	MOTION,
	ARROWS,
	SCENE_COLOR,
	OVERLAY_COLOR };

// Each render group has its own pass. Only the selected inputs order them.
static const vrx_work_id_t       overlay_id = OVERLAY, scene_id = SCENE;
static const vrx_logical_phase_t overlay_phase = {.id = 1, .groups = &overlay_id, .group_count = 1};
static const vrx_logical_phase_t scene_phase   = {.id = 2, .groups = &scene_id, .group_count = 1};
static const vrx_logical_pass_t  passes[]      = {
{.id = 1, .phases = &overlay_phase, .phase_count = 1},
{.id = 2, .phases = &scene_phase, .phase_count = 1}};

static bool inspect(const vrx_logical_desc_t *desc, FrameStats *stats)
{
	vrx_logical_t *logical = vrx_logical_build(desc);
	if (!logical)
		return SDL_SetError("%s", vrx_logical_error());
	vrx_graph_t *graph = vrx_graph_build(logical);
	if (!graph) {
		vrx_logical_free(logical);
		return SDL_SetError("%s", vrx_logical_error());
	}
	stats->declared = logical->desc->work_count;
	stats->live     = graph->live_count;
	vrx_graph_free(graph);
	vrx_logical_free(logical);
	return true;
}

bool render_frame(const Scene *scene, const Field *field, Vec2 scale, bool arrows, FrameStats *stats)
{
	vrx_renderer_t *renderer = scene->renderer;
	vrx_work_t      work[]   = {
    {.id = OVERLAY, .kind = VRX_WORK_RENDER, .name = "Velocity overlay"},
    {.id = SCENE, .kind = VRX_WORK_RENDER, .name = "Asteroids"},
    {.id = GENERATE, .kind = VRX_WORK_COMPUTE, .name = "Generate arrows"}};
	const vrx_root_t   present = {.kind = VRX_ROOT_PRESENT, .version = arrows ? OVERLAY_COLOR : SCENE_COLOR};
	vrx_logical_desc_t desc    = {
	   .work       = work,
	   .work_count = SDL_arraysize(work),
	   .passes     = passes,
	   .pass_count = SDL_arraysize(passes),
	   .roots      = &present,
	   .root_count = 1,
    };
	if (!vrx_renderer_begin_graph(renderer, &desc))
		return false;

	// Record the consumer first. Only the active prefix is a result this frame.
	vrx_encoder_t          encoder  = vrx_renderer_encoder(renderer, 0);
	uint32_t               vertices = field->count * ARROW_VERTICES;
	const vrx_gcmd_array_t overlay  = {
	 .geometry.vertices      = {.buffer = scene->arrows, .byte_size = vertices * sizeof(vertex_t)},
	 .geometry.vertex_stride = sizeof(vertex_t),
	 .geometry.count         = vertices,
	 .model_matrix           = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
	 .instance_count         = 1,
    };
	const vrx_render_draw_t lines = {.work = OVERLAY, .pipeline = scene->overlay, .material = scene->material};
	if (!vrx_render_array(encoder, lines, &overlay))
		goto rejected;

	vrx_gring_slice_t models, motion;
	if (!vrx_renderer_alloc(renderer, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, field->count, model_layout}, &models) ||
	    !vrx_renderer_alloc(renderer, &(vrx_allocation_t){VRX_ALLOC_STORAGE, field->count + 1, {0, sizeof(Vec2), 8}}, &motion))
		goto cancel;
	Vec2 *vectors = motion.cpu_ptr;
	vectors[0]    = scale;
	field_extract(field, scale, models.cpu_ptr, vectors + 1);
	const vrx_gcmd_indexed_t rocks = {
	.geometry       = scene->mesh,
	.instance_owner = models.instance_owner,
	.instances      = models.destination,
	.instance_count = field->count,
	};
	const vrx_render_draw_t bodies = {.work = SCENE, .pipeline = scene->scene, .material = scene->material};
	if (!vrx_render_indexed(encoder, bodies, &rocks))
		goto rejected;

	// Publish both uploads after extraction. Color versions share one target.
	const vrx_region_t color      = {.kind = VRX_TEXTURE_RANGE, .texture = scene->target};
	vrx_version_t      versions[] = {
    {0}, {0},
    {.id = MESH_VERTICES, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = rocks.geometry.vertices}},
    {.id = MESH_INDICES, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = rocks.geometry.indices}},
    {.id = ARROWS, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = overlay.geometry.vertices}},
    {.id = SCENE_COLOR, .extent = color},
    {.id = OVERLAY_COLOR, .extent = color}};
	if (!vrx_renderer_producer_version(renderer, models.request, MODELS, &versions[0]) ||
	    !vrx_renderer_producer_version(renderer, motion.request, MOTION, &versions[1])) {
		SDL_SetError("Cannot publish the joined asteroid inputs");
		goto cancel;
	}
	desc.versions      = versions;
	desc.version_count = SDL_arraysize(versions);

	const vrx_logical_draw_t read_arrows = {
	.geometry       = overlay.geometry,
	.vertices       = ARROWS,
	.instance_count = overlay.instance_count,
	.handles        = {lines.pipeline, lines.material},
	};
	const vrx_attachment_t load = {
	.view = scene->target, .load = VRX_LOAD, .store = VRX_STORE, .input = SCENE_COLOR, .output = OVERLAY_COLOR};
	work[0].render = &(vrx_render_group_t){.attachments = &load, .attachment_count = 1, .draws = &read_arrows, .draw_count = 1};

	const vrx_logical_draw_t read_mesh = {
	.geometry         = rocks.geometry,
	.vertices         = MESH_VERTICES,
	.indices          = MESH_INDICES,
	.instances        = rocks.instances,
	.instance_stride  = model_layout.stride,
	.instance_version = MODELS,
	.instance_count   = rocks.instance_count,
	.handles          = {bodies.pipeline, bodies.material},
	};
	const vrx_attachment_t clear = {
	.view = scene->target, .load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.025f, 0.045f, 0.09f, 1}, .output = SCENE_COLOR};
	work[1].render = &(vrx_render_group_t){.attachments = &clear, .attachment_count = 1, .draws = &read_mesh, .draw_count = 1};

	const vrx_access_t bindings[] = {
	{.version = MODELS, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ},
	{.version = MOTION, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ},
	{.version = ARROWS, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_WRITE}};
	work[2].accesses     = bindings;
	work[2].access_count = SDL_arraysize(bindings);
	work[2].dispatch     = &(vrx_dispatch_t){
	    .pipeline = scene->generate, .groups = {(field->count + ARROW_THREADS - 1) / ARROW_THREADS, 1, 1}};

	// Inspection borrows the joined inputs, which expire at submission.
	if (stats && !inspect(&desc, stats))
		goto cancel;
	bool submitted = vrx_renderer_end(renderer);
	if (submitted && !stats)
		return true;
	vrx_renderer_stats_t result = vrx_renderer_stats(renderer);
	if (stats)
		stats->renderer = result;
	return submitted || result.outcome == VRX_FRAME_SKIPPED;

rejected:
	SDL_SetError("%s", vrx_encoder_error());
cancel:
	vrx_renderer_cancel(renderer);
	return false;
}
