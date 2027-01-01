#include "graph.h"
#include <SDL3/SDL.h>
#include "../../../support/rendering/vertex.h"

_Static_assert(sizeof(Vec2) == 8 && sizeof(vertex_t) == 20, "Match the storage layout in arrows.comp");

enum { OVERLAY = 1,
	SCENE,
	GENERATE };
enum { MESH_VERTICES = 1,
	MESH_INDICES,
	BODIES,
	MOTION,
	ARROWS,
	SCENE_COLOR,
	OVERLAY_COLOR };

static vrx_version_t buffer(uint32_t id, uint32_t bytes, vrx_origin_t origin)
{
	return (vrx_version_t){.id = id, .slot = id, .origin = origin, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = bytes}};
}

// Only the setup compiler reads these declarations. Both root choices
// share the mesh, body records and one frame color slot.
vrx_execution_plan_t *scene_plan(const Scene *scene)
{
	const vrx_texture_view_t color      = {.mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR};
	const vrx_version_t      versions[] = {
    buffer(MESH_VERTICES, scene->mesh.vertices.byte_size, VRX_IMPORTED_INITIALIZED),
    buffer(MESH_INDICES, scene->mesh.indices.byte_size, VRX_IMPORTED_INITIALIZED),
    buffer(BODIES, MAX_ASTEROIDS * sizeof(Asteroid), VRX_IMPORTED_INITIALIZED),
    buffer(MOTION, (MAX_ASTEROIDS + 1) * sizeof(Vec2), VRX_IMPORTED_INITIALIZED),
    buffer(ARROWS, MAX_ASTEROIDS * ARROW_VERTICES * sizeof(vertex_t), VRX_PRODUCED),
    {.id = SCENE_COLOR, .slot = SCENE_COLOR, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}},
    {.id = OVERLAY_COLOR, .slot = SCENE_COLOR, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}},
    };
	const vrx_plan_buffer_t arrays[] = {
	{MESH_VERTICES, {0, scene->mesh.vertex_stride, 4}, 0},
	{MESH_INDICES, {0, VRX_INDEX_U16, 2}, 0},
	{BODIES, asteroid_layout, BODIES},
	{MOTION, {0, sizeof(Vec2), 8}, MOTION},
	{ARROWS, {0, sizeof(vertex_t), 4}, ARROWS},
	};
	const vrx_access_t geometry[] = {
	{.version = MESH_VERTICES, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_VERTEX},
	{.version = MESH_INDICES, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_INDEX},
	{.version = BODIES, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE},
	};
	const vrx_access_t generate[] = {
	{.version = BODIES, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE},
	{.version = MOTION, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE},
	{.version = ARROWS, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_WRITE},
	};
	const vrx_access_t       arrows  = {.version = ARROWS, .stage = VRX_STAGE_INPUT, .role = VRX_ACCESS_VERTEX};
	const vrx_attachment_t   clear   = {.view = color, .output = SCENE_COLOR, .load = VRX_CLEAR, .store = VRX_STORE, .clear = {0.025f, 0.045f, 0.09f, 1.0f}};
	const vrx_attachment_t   load    = {.view = color, .input = SCENE_COLOR, .output = OVERLAY_COLOR, .load = VRX_LOAD, .store = VRX_STORE};
	const vrx_render_group_t bodies  = {.attachments = &clear, .attachment_count = 1};
	const vrx_render_group_t overlay = {.attachments = &load, .attachment_count = 1};
	const vrx_work_t         work[]  = {
    {.id = SCENE, .name = "Scene", .render = &bodies, .accesses = geometry, .access_count = SDL_arraysize(geometry)},
    {.id = GENERATE, .name = "Generate arrows", .kind = VRX_WORK_COMPUTE, .accesses = generate, .access_count = SDL_arraysize(generate)},
    {.id = OVERLAY, .name = "Overlay", .render = &overlay, .accesses = &arrows, .access_count = 1},
    };
	const vrx_logical_phase_t phases[] = {
	{SCENE, VRX_PHASE_STRICT, &(vrx_work_id_t){SCENE}, 1},
	{OVERLAY, VRX_PHASE_STRICT, &(vrx_work_id_t){OVERLAY}, 1},
	};
	const vrx_logical_pass_t passes[]  = {{SCENE, phases, 1}, {OVERLAY, phases + 1, 1}};
	const vrx_root_t         roots[]   = {{VRX_ROOT_PRESENT, SCENE_COLOR}, {VRX_ROOT_PRESENT, OVERLAY_COLOR}};
	const vrx_root_set_t     choices[] = {{roots, 1}, {roots + 1, 1}};
	return vrx_plan_compile(&(vrx_graph_definition_t){
	.versions      = versions,
	.version_count = SDL_arraysize(versions),
	.buffers       = arrays,
	.buffer_count  = SDL_arraysize(arrays),
	.work          = work,
	.work_count    = SDL_arraysize(work),
	.passes        = passes,
	.pass_count    = SDL_arraysize(passes),
	.choices       = choices,
	.choice_count  = SDL_arraysize(choices),
	});
}

vrx_frame_outcome_t render_frame(const Scene *scene, const Field *field, bool show_arrows)
{
	const uint32_t count = field->count;
	if (!vrx_renderer_begin_plan(scene->renderer, scene->plan, show_arrows, scene->target))
		return VRX_FRAME_FAILED;
	vrx_encoder_t encoder = vrx_renderer_encoder(scene->renderer, 0);

	const vrx_allocation_t instances = {VRX_ALLOC_INSTANCE, count, asteroid_layout};
	Asteroid              *bodies    = vrx_graph_alloc(encoder, BODIES, &instances);
	if (!bodies)
		goto cancel;
	const vrx_allocation_t velocities = {VRX_ALLOC_STORAGE, count + 1, {.stride = sizeof(Vec2), .alignment = 8}};
	Vec2                  *motion     = vrx_graph_alloc(encoder, MOTION, &velocities);
	if (!motion)
		goto cancel;

	motion[0] = scene->projection;
	field_extract(field, bodies, motion + 1);

	const vrx_mesh_t mesh = {MESH_VERTICES, MESH_INDICES};
	if (!vrx_graph_mesh(encoder, mesh, &scene->mesh))
		goto cancel;

	// Only the active prefix of the resident buffer is produced this frame.
	const vrx_vertex_range_t arrows = {
	.buffer = scene->arrows,
	.count  = count * ARROW_VERTICES,
	.stride = sizeof(vertex_t),
	.origin = VRX_PRODUCED,
	};
	if (!vrx_graph_vertices(encoder, ARROWS, &arrows))
		goto cancel;

	// Both draws are checked even when the scene alone is selected.
	const vrx_graph_array_t overlay = {
	.id       = OVERLAY,
	.bindings = {.pipeline = scene->overlay, .material = scene->material},
	.vertices = ARROWS,
	.model    = VRX_IDENTITY_MATRIX,
	};
	if (!vrx_graph_draw_array(encoder, &overlay))
		goto cancel;

	const vrx_graph_indexed_t asteroids = {
	.id        = SCENE,
	.bindings  = {.pipeline = scene->scene, .material = scene->material},
	.mesh      = mesh,
	.instances = BODIES,
	};
	if (!vrx_graph_draw_indexed(encoder, &asteroids))
		goto cancel;

	const vrx_dispatch_t generate = {
	.pipeline = scene->generate,
	.groups   = {(count + ARROW_THREADS - 1) / ARROW_THREADS, 1, 1},
	};
	if (!vrx_plan_dispatch(encoder, GENERATE, generate))
		goto cancel;
	vrx_renderer_end(scene->renderer);
	return vrx_renderer_stats(scene->renderer).outcome;
cancel:
	if (vrx_renderer_cancel(scene->renderer))
		SDL_SetError("Cannot record asteroid frame: %s", vrx_encoder_error());
	return VRX_FRAME_FAILED;
}
